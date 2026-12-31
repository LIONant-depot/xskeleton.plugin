#ifndef XSKELETON_DESCRIPTOR_H
#define XSKELETON_DESCRIPTOR_H
#pragma once

#include "plugins/xmaterial_instance.plugin/source/xmaterial_instance_xgpu_rsc_loader.h"
#include "plugins/xgeom_skin.plugin/source/xgeom_skin_xgpu_rsc_loader.h"     // (xrsc::geom_skin: the editor-only PreviewSkin)
#include "plugins/xskeleton.plugin/source/xskeleton_details.h"
#include "plugins/xskeleton.plugin/source/xskeleton.h"
#include <functional>
#include <format>

namespace xskeleton_desc
{
    inline static constexpr auto    resource_type_guid_v    = xresource::type_guid(xresource::guid_generator::Instance64FromString("xSkeleton"));

    static constexpr wchar_t        mesh_filter_v[]         = L"Skeleton\0 *.fbx; *.obj; *.blend\0Any Thing\0 *.*\0";

    // Author-time transform: Euler radians, not a quaternion - nothing here is ever blended or
    // interpolated (it's a static authored value, converted once by the compiler), so there's no
    // correctness reason to pay for quaternion editing, and Euler is friendlier in a property grid.
    // Same shape as xgeom_static's pre_transform.
    struct transform
    {
        xmath::fvec3        m_Scale         = xmath::fvec3::fromOne();
        xmath::fvec3        m_Rotation      = xmath::fvec3::fromZero();   // degrees (X pitch, Y yaw, Z roll: the compiler's ApplyPreTransform)
        xmath::fvec3        m_Translation   = xmath::fvec3::fromZero();
        bool                m_EditorLockScale = true;       // editor only: the Scale lock toggle (editing one axis scales all three)

        XPROPERTY_DEF
        ( "Transform", transform
        , obj_scope<"Scale", xproperty::settings::vector3_group
            , obj_member<"X", &xmath::LockedScaleAxis<transform, &transform::m_Scale, &transform::m_EditorLockScale, 0>>
            , obj_member<"Y", &xmath::LockedScaleAxis<transform, &transform::m_Scale, &transform::m_EditorLockScale, 1>>
            , obj_member<"Z", &xmath::LockedScaleAxis<transform, &transform::m_Scale, &transform::m_EditorLockScale, 2>>
            >
        , obj_member<"EditorLockScale", &transform::m_EditorLockScale, member_flags<flags::DONT_SHOW>>
        , obj_member<"Rotation",        &transform::m_Rotation >
        , obj_member<"Translation",     &transform::m_Translation >
        )
    };
    XPROPERTY_REG(transform)

    // A bone is a bone, whether or not any animation clip ever supplies it a curve.
    // NORMAL   - Expected to receive animation curve data.
    // VIRTUAL  - Never receives curve data from a clip. Its pose is supplied by something outside the
    //            core animation evaluator (a weighted average of other bones, physics/IK, or a static
    //            authored offset for an attachment socket).
    enum class bone_type : std::uint8_t
    { NORMAL
    , VIRTUAL
    };

    // A bone's intent as the user set it: AUTO follows xskeleton::SuggestIntent (the name), the rest are the user's choice (NONE included)
    enum class bone_intent : std::uint8_t
    { AUTO
    , NONE
    , MOTION
    , FACING
    , LOOK_AT
    , IK_TARGET
    };

    static constexpr auto bone_intent_v = std::array
    { xproperty::settings::enum_item("Auto",      bone_intent::AUTO)
    , xproperty::settings::enum_item("None",      bone_intent::NONE)
    , xproperty::settings::enum_item("Motion",    bone_intent::MOTION)
    , xproperty::settings::enum_item("Facing",    bone_intent::FACING)
    , xproperty::settings::enum_item("Look-at",   bone_intent::LOOK_AT)
    , xproperty::settings::enum_item("IK target", bone_intent::IK_TARGET)
    };

    // The intent a bone ends up with: the user's, or the suggestion from its (raw) name
    inline xskeleton::intent ResolveIntent(bone_intent Override, std::string_view RawName) noexcept
    {
        switch (Override)
        {
        case bone_intent::AUTO:      return xskeleton::SuggestIntent(RawName);
        case bone_intent::MOTION:    return xskeleton::intent::MOTION;
        case bone_intent::FACING:    return xskeleton::intent::FACING;
        case bone_intent::LOOK_AT:   return xskeleton::intent::LOOK_AT;
        case bone_intent::IK_TARGET: return xskeleton::intent::IK_TARGET;
        default:                     return xskeleton::intent::NONE;
        }
    }

    static constexpr auto bone_type_v = std::array
    { xproperty::settings::enum_item("NORMAL",  bone_type::NORMAL)
    , xproperty::settings::enum_item("VIRTUAL", bone_type::VIRTUAL)
    };

    // What a bone is (R170, Tomas 2026-11-27): a Bone (skinned and animated), Virtual (procedural: no animation data), Rig (no vertices: a
    // control). Auto: not known yet (worked out from the skins and animations when there are any; never from the bone's name). Whether it
    // is a socket (an attach point) is its own flag, Expose: any bone can be one.
    enum class bone_kind : std::uint8_t { AUTO, REGULAR, VIRTUAL, RIG };
    // What Auto does with a bone it cannot classify (no weights, no children, no clip): Tomas 2026-11-27
    enum class unknown_bones : std::uint8_t { KEEP_UNKNOWN, AS_BONE, DELETE };
    static constexpr auto unknown_bones_v = std::array
    { xproperty::settings::enum_item("Keep as Unknown", unknown_bones::KEEP_UNKNOWN)
    , xproperty::settings::enum_item("Bone",            unknown_bones::AS_BONE)
    , xproperty::settings::enum_item("Delete",          unknown_bones::DELETE)
    };

    static constexpr auto bone_kind_v = std::array
    { xproperty::settings::enum_item("Auto",    bone_kind::AUTO)
    , xproperty::settings::enum_item("Bone",    bone_kind::REGULAR)
    , xproperty::settings::enum_item("Virtual", bone_kind::VIRTUAL)
    , xproperty::settings::enum_item("Rig",     bone_kind::RIG)
    };

    // A sparse override entry for one imported bone, matched BY NAME against the raw import (see
    // xskeleton_compiler.cpp's CollectOverrides, which flattens this tree into a name->override map
    // before compiling - tree position doesn't affect matching). m_Bones (children) is still here
    // because the tree SHAPE mirrors the real skeleton hierarchy (kept in sync by MergeWithDetails),
    // which is what makes this browsable/editable as a real hierarchy in the property panel instead
    // of a flat, order-independent bag of 70+ entries.
    struct bone
    {
        std::string             m_Name          = {};                    // Unique within this skeleton. Bones are matched by name across skin/animation/retargeting at author time - stays the RAW imported name so overrides keep matching across re-imports even after a rename (see m_Rename).
        std::string             m_Rename        = {};                    // If non-empty, this bone's compiled/output name instead of m_Name (mirrors xgeom_static's ungroup_mesh: original identity kept separate from the editable output name).
        bone_type               m_Type          = bone_type::NORMAL;    // (old: Kind says it now; still read)
        bone_kind               m_Kind          = bone_kind::AUTO;
        bool                    m_bExpose       = false;                 // Show as a socket/attachment point in editors that consume this skeleton.
        bool                    m_bDeleteBone   = false;                 // Marks this (imported) bone for removal from the compiled skeleton.
        bool                    m_bKeepBone     = false;                 // The user keeps this bone whatever the skeleton's rules say (DropUnusedRig, UnknownBones Delete): the user has the final word
        int                     m_LODLevel      = 0;                     // Highest LOD index at which this bone is still active; frozen at its rest pose beyond it. 0 = always active.
        bone_intent             m_Intent        = bone_intent::AUTO;     // What the bone is for (xskeleton::intent); AUTO: the suggestion from its name
        std::vector<bone>       m_Bones         = {};                    // Children - see the struct comment.

        XPROPERTY_DEF
        ( "Bone", bone
        , obj_member<"Name",         &bone::m_Name, member_flags< flags::SHOW_READONLY> >
        , obj_member<"Rename",       &bone::m_Rename >
        , obj_member<"Kind",         &bone::m_Kind, member_enum_span<bone_kind_v>, member_help<"What the bone is. Bone: skinned and animated. Virtual: driven by code, no animation data. Rig: a control, no vertices. Auto: not known yet (from the skins and animations when there are any)"> >
        , obj_member<"Type",         &bone::m_Type, member_enum_span<bone_type_v>, member_flags<flags::DONT_SHOW> >
        , obj_member<"Expose",       &bone::m_bExpose, member_help<"A socket: an attach point (a prop in the hand). Any bone can be one"> >
        , obj_member<"DeleteBone",   &bone::m_bDeleteBone, member_help<"Leave this bone out of the compiled skeleton (your choice: it wins over the skeleton's rules)"> >
        , obj_member<"KeepBone",     &bone::m_bKeepBone, member_help<"Keep this bone even when a skeleton rule (DropUnusedRig, UnknownBones Delete) would leave it out (your choice wins)"> >
        , obj_member<"LODLevel",     &bone::m_LODLevel >
        , obj_member<"Intent",       &bone::m_Intent, member_enum_span<bone_intent_v> >
        , obj_member<"Bones",        &bone::m_Bones >
        )
    };
    XPROPERTY_REG(bone)

    struct mask_entry
    {
        std::string    m_BoneName  = {};
        float          m_Weight    = 1.0f;

        XPROPERTY_DEF
        ( "MaskEntry", mask_entry
        , obj_member<"BoneName",    &mask_entry::m_BoneName >
        , obj_member<"Weight",      &mask_entry::m_Weight >
        )
    };
    XPROPERTY_REG(mask_entry)

    // A named per-bone weight table (e.g. "UpperBody", "LowerBody"). Sparse here (bones not listed
    // default to weight 0) - the compiler bakes it into a dense, fixed-point array sized to the full
    // skeleton. Masking/blending math itself is the animation system's job; the skeleton only owns
    // this name -> weight-table mapping.
    struct mask_group
    {
        std::string                 m_Name      = {};
        std::vector<mask_entry>     m_Entries   = {};

        XPROPERTY_DEF
        ( "MaskGroup", mask_group
        , obj_member<"Name",        &mask_group::m_Name >
        , obj_member<"Entries",     &mask_group::m_Entries >
        )
    };
    XPROPERTY_REG(mask_group)

    // IK limbs (R187/R188): a parent chain from Start down to End and what its end does. Auto: the guess (bone names, else shape);
    // Custom: this list is the truth, even empty (no limb IK - a door). Foot IK uses Plant limbs of three bones (thigh -> calf -> foot).
    enum class limb_setup : std::uint8_t { AUTO, CUSTOM };
    static constexpr auto limb_setup_v = std::array
    { xproperty::settings::enum_item("Auto (guessed)", limb_setup::AUTO)
    , xproperty::settings::enum_item("Custom (this list)", limb_setup::CUSTOM)
    };
    enum class limb_use : std::uint8_t { PLANT, REACH, NONE, TAIL, EAR };
    static constexpr auto limb_use_v = std::array
    { xproperty::settings::enum_item("Plant", limb_use::PLANT)
    , xproperty::settings::enum_item("Reach", limb_use::REACH)
    , xproperty::settings::enum_item("None",  limb_use::NONE)
    , xproperty::settings::enum_item("Tail",  limb_use::TAIL)
    , xproperty::settings::enum_item("Ear",   limb_use::EAR)
    };
    struct limb
    {
        std::string m_Name  = {};
        std::string m_Start = {};
        std::string m_End   = {};
        limb_use    m_Use   = limb_use::PLANT;

        XPROPERTY_DEF
        ( "Limb", limb
        , obj_member<"Name",  &limb::m_Name,  member_help<"A label for you (Left leg, Front left paw, Tail)">>
        , obj_member<"Start", &limb::m_Start, member_help<"The first bone of the chain (a thigh)">>
        , obj_member<"End",   &limb::m_End,   member_help<"The last bone of the chain (a foot); it must be under Start">>
        , obj_member<"Use",   &limb::m_Use,   member_enum_span<limb_use_v>, member_help<"Plant: the end stays on the ground (foot IK). Reach: the end goes to targets (a hand). Tail, Ear: from the body to its tip; it moves by itself and shows a mood. None: no IK on it, and it is not taken for a tail or an ear">>
        )
    };
    XPROPERTY_REG(limb)

    //--------------------------------------------------------------------------------------
    // Joint limits (xLION_Docs animation_skeleton_joints_design_v2): the skeleton owns ONE accepted limit model. Off by default: a skeleton
    // without limits behaves as before (every joint free) until someone turns them on. On: every bone resolves from its override, else
    // the pinned profile (through the bone mapping), else Unspecified (free). Angles in degrees here, radians compiled.
    enum class joint_limits_mode : std::uint8_t { OFF, ON };
    static constexpr auto joint_limits_mode_v = std::array
    { xproperty::settings::enum_item("Off", joint_limits_mode::OFF)
    , xproperty::settings::enum_item("On",  joint_limits_mode::ON)
    };
    enum class joint_profile : std::uint8_t { NONE, HUMANOID_V1, HUMANOID_V2, HUMANOID_V3, HUMANOID_V4, CREATURE_V1 };
    static constexpr auto joint_profile_v = std::array
    { xproperty::settings::enum_item("None",        joint_profile::NONE)
    , xproperty::settings::enum_item("Humanoid v1", joint_profile::HUMANOID_V1)
    , xproperty::settings::enum_item("Humanoid v2", joint_profile::HUMANOID_V2)
    , xproperty::settings::enum_item("Humanoid v3", joint_profile::HUMANOID_V3)
    , xproperty::settings::enum_item("Humanoid v4", joint_profile::HUMANOID_V4)      // v3 + fingers, Driven helpers, a generic limit on every other bone
    , xproperty::settings::enum_item("Creature v1", joint_profile::CREATURE_V1)      // a body that is not a person's: by its shape (xanimation_creature_joints.h)
    };
    // The skeleton template (a family recipe, xanimation_skeleton_family.h): Auto detects it, None uses none; names match the recipes
    enum class skeleton_template : std::uint8_t { AUTO, NONE, XLION_HUMANOID, MIXAMO, UE5_MANNEQUIN, UE4_MANNEQUIN, BIPED, REALLUSION_CC, AUTO_RIG_PRO };
    static constexpr auto skeleton_template_v = std::array
    { xproperty::settings::enum_item("Auto",           skeleton_template::AUTO)
    , xproperty::settings::enum_item("None",           skeleton_template::NONE)
    , xproperty::settings::enum_item("xLION Humanoid", skeleton_template::XLION_HUMANOID)
    , xproperty::settings::enum_item("Mixamo",         skeleton_template::MIXAMO)
    , xproperty::settings::enum_item("UE5 Mannequin",  skeleton_template::UE5_MANNEQUIN)
    , xproperty::settings::enum_item("UE4 Mannequin",  skeleton_template::UE4_MANNEQUIN)
    , xproperty::settings::enum_item("3ds Max Biped",  skeleton_template::BIPED)
    , xproperty::settings::enum_item("Reallusion CC",  skeleton_template::REALLUSION_CC)
    , xproperty::settings::enum_item("Auto-Rig Pro",   skeleton_template::AUTO_RIG_PRO)
    };
    enum class joint_geometry : std::uint8_t { FREE, FIXED, HINGE, BALL };
    static constexpr auto joint_geometry_v = std::array
    { xproperty::settings::enum_item("Free",  joint_geometry::FREE)
    , xproperty::settings::enum_item("Fixed", joint_geometry::FIXED)
    , xproperty::settings::enum_item("Hinge", joint_geometry::HINGE)
    , xproperty::settings::enum_item("Ball",  joint_geometry::BALL)
    };
    enum class joint_axis : std::uint8_t { FREE, LIMITED, LOCKED };
    static constexpr auto joint_axis_v = std::array
    { xproperty::settings::enum_item("Free",    joint_axis::FREE)
    , xproperty::settings::enum_item("Limited", joint_axis::LIMITED)
    , xproperty::settings::enum_item("Locked",  joint_axis::LOCKED)
    };
    enum class joint_source : std::uint8_t { CUSTOM, FITTED, PRESET };
    static constexpr auto joint_source_v = std::array
    { xproperty::settings::enum_item("Custom", joint_source::CUSTOM)
    , xproperty::settings::enum_item("Fitted", joint_source::FITTED)
    , xproperty::settings::enum_item("Preset", joint_source::PRESET)      // a preset value copied in on purpose (then edited or not)
    };
    enum class joint_review : std::uint8_t { PENDING, REVIEWED, NEEDS_REVIEW };
    static constexpr auto joint_review_v = std::array
    { xproperty::settings::enum_item("Pending",      joint_review::PENDING)
    , xproperty::settings::enum_item("Reviewed",     joint_review::REVIEWED)
    , xproperty::settings::enum_item("Needs review", joint_review::NEEDS_REVIEW)
    };

    // One bone's override (absent: the bone resolves from the profile). Matched by the bone's compiled name; an override that names no
    // bone is a compile warning, never attached to another bone.
    struct joint_override
    {
        std::string     m_BoneName      = {};
        joint_source    m_Source        = joint_source::CUSTOM;
        joint_geometry  m_Geometry      = joint_geometry::BALL;
        bool            m_bFrameSet     = false;                          // false: the suggested frame
        xmath::fquat    m_Frame         = xmath::fquat::fromIdentity();   // the joint frame in the bone's frame (x the long axis, z the hinge axis)
        float           m_HingeMin      = 0, m_HingeMax = 0;              // degrees
        joint_axis      m_SwingY        = joint_axis::LIMITED, m_SwingZ = joint_axis::LIMITED, m_Twist = joint_axis::LIMITED;
        xmath::fvec2    m_SwingCentre   = { 0, 0 };                       // degrees (y, z)
        xmath::fvec2    m_SwingRadius   = { 45, 45 };                     // degrees (y, z)
        float           m_TwistCentre   = 0, m_TwistHalf = 45;            // degrees
        xmath::fvec3    m_Relaxed       = { 0, 0, 0 };                    // the relaxed pose (C64), degrees: swing y, swing z, twist (a hinge: z); 0 = the rest
        float           m_Tone          = 1;                              // how strongly the joint returns to it (x the body's passive stiffness; 0: no preference)
        joint_review    m_Review       = joint_review::PENDING;
        std::string     m_ReviewedHash  = {};                             // the hash of the fields reviewed: a later change invalidates the review
        std::string     m_Provenance    = {};                             // where the values came from (a preset, the clips analyzed, a mirror)

        XPROPERTY_DEF
        ( "JointOverride", joint_override
        , obj_member<"BoneName",     &joint_override::m_BoneName >
        , obj_member<"Source",       &joint_override::m_Source,   member_enum_span<joint_source_v> >
        , obj_member<"Geometry",     &joint_override::m_Geometry, member_enum_span<joint_geometry_v> >
        , obj_member<"FrameSet",     &joint_override::m_bFrameSet >
        , obj_member<"Frame",        &joint_override::m_Frame >
        , obj_member<"HingeMin",     &joint_override::m_HingeMin >
        , obj_member<"HingeMax",     &joint_override::m_HingeMax >
        , obj_member<"SwingY",       &joint_override::m_SwingY,   member_enum_span<joint_axis_v> >
        , obj_member<"SwingZ",       &joint_override::m_SwingZ,   member_enum_span<joint_axis_v> >
        , obj_member<"Twist",        &joint_override::m_Twist,    member_enum_span<joint_axis_v> >
        , obj_member<"SwingCentre",  &joint_override::m_SwingCentre >
        , obj_member<"SwingRadius",  &joint_override::m_SwingRadius >
        , obj_member<"TwistCentre",  &joint_override::m_TwistCentre >
        , obj_member<"TwistHalf",    &joint_override::m_TwistHalf >
        , obj_member<"Relaxed",      &joint_override::m_Relaxed,  member_help<"The relaxed pose (degrees: swing y, swing z, twist; a hinge uses z): where the joint settles with no effort, like tendons and muscles at rest. 0 0 0 = the skeleton's rest. Read by the ragdoll's passive spring.">>
        , obj_member<"Tone",         &joint_override::m_Tone,     member_help<"How strongly the joint returns to its relaxed pose: a scale of the body's passive stiffness (1 normal, 0 no preference).">>
        , obj_member<"Review",       &joint_override::m_Review,   member_enum_span<joint_review_v> >
        , obj_member<"ReviewedHash", &joint_override::m_ReviewedHash, member_flags<flags::SHOW_READONLY> >
        , obj_member<"Provenance",   &joint_override::m_Provenance >
        )
    };
    XPROPERTY_REG(joint_override)

    // a saved test pose (editor only, the compiler never reads it): a request the limits must keep allowing - re-run after every limit edit
    struct pose_check_pin
    {
        std::string     m_BoneName  = {};
        int             m_Mode      = 3;                                // 1 position, 2 rotation, 3 both
        xmath::fvec3    m_Position  = { 0, 0, 0 };                      // model space
        xmath::fquat    m_Rotation  = xmath::fquat::fromIdentity();

        XPROPERTY_DEF
        ( "PoseCheckPin", pose_check_pin
        , obj_member<"BoneName", &pose_check_pin::m_BoneName >
        , obj_member<"Mode",     &pose_check_pin::m_Mode >
        , obj_member<"Position", &pose_check_pin::m_Position >
        , obj_member<"Rotation", &pose_check_pin::m_Rotation >
        )
    };
    XPROPERTY_REG(pose_check_pin)

    // One pose of a saved test (Tomas 2026-11-30): a bone pulled to a point. A test solves its poses in order; each reached point is then
    // pinned (position) while the next is solved; the test stops at the first pose that misses
    struct pose_check_step
    {
        std::string     m_BoneName  = {};                   // the pulled bone (its first child is the effector)
        xmath::fvec3    m_Target    = { 0, 0, 0 };          // model space
        float           m_Twist     = 0;                    // degrees about the limb
        bool            m_bSwivel   = false;
        xmath::fvec3    m_Swivel    = { 0, 0, 0 };
        bool            m_bRotate   = false;                            // a full rotation asked of the effector (the gizmo's Rotate on the held target), instead of the twist
        xmath::fquat    m_Rotation  = xmath::fquat::fromIdentity();     // model space

        XPROPERTY_DEF
        ( "PoseCheckStep", pose_check_step
        , obj_member<"BoneName", &pose_check_step::m_BoneName >
        , obj_member<"Target",   &pose_check_step::m_Target >
        , obj_member<"Twist",    &pose_check_step::m_Twist >
        , obj_member<"Swivel",   &pose_check_step::m_bSwivel >
        , obj_member<"SwivelAt", &pose_check_step::m_Swivel >
        , obj_member<"Rotate",   &pose_check_step::m_bRotate >
        , obj_member<"Rotation", &pose_check_step::m_Rotation >
        )
    };
    XPROPERTY_REG(pose_check_step)

    struct pose_check
    {
        std::string                 m_Name      = {};
        std::string                 m_BoneName  = {};                   // the pulled bone (its first child is the effector)
        xmath::fvec3                m_Target    = { 0, 0, 0 };          // where the effector is asked to be (model space)
        float                       m_Twist     = 0;                    // degrees about the limb
        bool                        m_bSwivel   = false;
        xmath::fvec3                m_Swivel    = { 0, 0, 0 };          // where the pulled bone's joint is asked to be (model space)
        bool                        m_bPlantFeet = false;
        std::vector<pose_check_pin> m_Pins      = {};
        std::vector<pose_check_step> m_Steps    = {};                   // the poses, in order (a test saved before poses existed has none: BoneName... above is its one pose)

        // the poses to solve: Steps, else the one pose of a test saved before poses existed
        std::vector<pose_check_step> Poses() const { if (!m_Steps.empty() || m_BoneName.empty()) return m_Steps; return { { m_BoneName, m_Target, m_Twist, m_bSwivel, m_Swivel } }; }

        XPROPERTY_DEF
        ( "PoseCheck", pose_check
        , obj_member<"Name",      &pose_check::m_Name >
        , obj_member<"BoneName",  &pose_check::m_BoneName >
        , obj_member<"Target",    &pose_check::m_Target >
        , obj_member<"Twist",     &pose_check::m_Twist >
        , obj_member<"Swivel",    &pose_check::m_bSwivel >
        , obj_member<"SwivelAt",  &pose_check::m_Swivel >
        , obj_member<"PlantFeet", &pose_check::m_bPlantFeet >
        , obj_member<"Pins",      &pose_check::m_Pins >
        , obj_member<"Poses",     &pose_check::m_Steps >
        )
    };
    XPROPERTY_REG(pose_check)

    struct descriptor : xresource_pipeline::descriptor::base
    {
        using parent = xresource_pipeline::descriptor::base;

        void SetupFromSource(std::string_view FileName) override
        {
        }

        std::string SuggestedName() const noexcept override { return NameOfFile(m_ImportAsset); }

        void SetupNew() noexcept override { m_bAutoUnits = true; }

        void Validate(std::vector<std::string>& Errors) const noexcept override
        {
        }

        int findMaskGroup(std::string_view Name)
        {
            for (auto& E : m_MaskGroups)
                if (E.m_Name == Name) return static_cast<int>(&E - m_MaskGroups.data());
            return -1;
        }

        static bone* FindChildBone(bone& Node, std::string_view Name) noexcept
        {
            for (auto& Child : Node.m_Bones)
                if (Child.m_Name == Name) return &Child;
            return nullptr;
        }

        // Same job as xgeom_static::descriptor::MergeWithDetails for meshes/nodes - reconciles this
        // override tree against a freshly (re-)imported skeleton so it always has "one entry per
        // bone", browsable/editable as a whole, not just whichever bones someone has already curated.
        // Called from the editor on selection/reload, not the compiler (which only ever reads this,
        // matching by name - see CollectOverrides - so tree SHAPE doesn't affect correctness; it's
        // purely for human browsing/editing).
        //
        // Walks m_RootBone and Details.m_RootBone TOGETHER, level by level, so a new bone gets
        // inserted under its real parent - not flatly dumped under root regardless of where it
        // actually sits - and a bone removed/renamed/reparented in the source gets pruned from
        // wherever it used to be. m_RootBone.m_Name gets kept in sync with the real root's name here
        // too: leaving it blank was a real bug - the "is this bone the root" check the caller used to
        // do elsewhere never matched anything, so the real root bone ended up ALSO added as an
        // ordinary child - two "root bones" in the property panel, one anonymous (m_RootBone itself)
        // and one named (the duplicate). Since m_RootBone is an ordinary `bone` (see its own comment)
        // being the root is just "reachable via this field instead of someone else's m_Bones", not a
        // different shape - so keeping its name in sync here needs no special-casing either.
        std::vector<std::string> MergeWithDetails(const details& Details)
        {
            std::vector<std::string> Messages;

            std::function<void(bone&, const details::bone&)> Reconcile = [&](bone& Node, const details::bone& Src)
            {
                Node.m_Name = Src.m_Name;

                for (int i = 0; i < static_cast<int>(Node.m_Bones.size()); ++i)
                {
                    bool bStillAChild = false;
                    for (auto& SrcChild : Src.m_Children)
                        if (SrcChild.m_Name == Node.m_Bones[i].m_Name) { bStillAChild = true; break; }
                    if (bStillAChild) continue;

                    // (an entry that sets nothing, nor do any under it, goes without a word: it was only the tree of an earlier import)
                    const std::function<bool(const bone&)> Sets = [&](const bone& B) { return !B.m_Rename.empty() || B.m_Type != bone_type::NORMAL || B.m_Kind != bone_kind::AUTO || B.m_bExpose || B.m_bDeleteBone
                                                                                            || B.m_bKeepBone || B.m_LODLevel != 0 || B.m_Intent != bone_intent::AUTO || std::ranges::any_of(B.m_Bones, Sets); };
                    if (Sets(Node.m_Bones[i])) Messages.push_back(std::format("WARNING: Bone [{}] no longer found under its parent in the imported skeleton - removing its override.", Node.m_Bones[i].m_Name));
                    Node.m_Bones.erase(Node.m_Bones.begin() + i);
                    --i;
                }

                for (auto& SrcChild : Src.m_Children)
                {
                    bone* pChild = FindChildBone(Node, SrcChild.m_Name);
                    if (!pChild)
                    {
                        Node.m_Bones.push_back(bone{ .m_Name = SrcChild.m_Name });
                        pChild = &Node.m_Bones.back();
                    }
                    Reconcile(*pChild, SrcChild);
                }
            };

            if (!Details.m_RootBone.m_Name.empty())
                Reconcile(m_RootBone, Details.m_RootBone);

            return Messages;
        }

        std::wstring                m_ImportAsset   = {};
        std::wstring                m_AnimationAsset = {};    // R170: a file with clips on this skeleton (when the import has none): a skinned bone no clip moves is Virtual
        bool                         m_bAutoUnits    = false; // the units of the file to meters, before the PreTransform: on for a new descriptor (SetupNew), off for one from before it (its scale is the user's)
        transform                    m_PreTransform  = {};    // Author-time scale/origin correction applied before compiling (imported skeletons are often at the wrong scale/pivot).
        transform                    m_PostTransform = {};    // The correction between the frozen pose / the animations and the bind data of the skins (the model was rotated while it was animated): applied to the frozen pose (the rest of the root) BEFORE the PreTransform, and to the root of every clip of the animations that use this skeleton, in the same way: both agree. Not to the bind data nor the skins.
        bone                         m_RootBone      = {};    // A skeleton has exactly one root (matches the existing runtime convention: bone 0 is always the sole root) - reached through this field rather than through someone else's m_Bones, but otherwise an ordinary `bone`, same shape as any other.
        std::vector<mask_group>     m_MaskGroups    = {};
        bool                        m_bAutoKinds    = true;   // R170: a bone whose Kind is Auto takes the kind worked out from the skin weights; off: Unknown until set
        unknown_bones               m_UnknownBones  = unknown_bones::KEEP_UNKNOWN;   // R170: Auto's leftovers - kept Unknown, taken as Bones, or deleted
        xrsc::geom_skin             m_PreviewSkin   = {};     // editor only (the compiler never reads it): the skin the Skeleton editor draws under the bones
        bool                        m_bDropUnusedRig = false; // R170: Rig bones are left out of the compiled skeleton (the root, sockets and bones with an intent stay). Off by default: on, an existing skeleton shrinks and its skins must be recompiled (they do not depend on it yet)
        bool                        m_bCompactTree  = false;  // the bone tree is too deep for xproperty's paths: RootBone is empty in the properties, the tree follows as the "BoneOverrides" table
        joint_limits_mode           m_JointLimits   = joint_limits_mode::OFF;       // Off: every joint free, as before (existing skeletons stay off until turned on)
        skeleton_template           m_Template      = skeleton_template::AUTO;      // the family template: Auto detects it (suggests only; nothing is changed by it)
        limb_setup                  m_LimbSetup     = limb_setup::AUTO;   // R187/R188: Auto = the guess (as before); Custom = m_Limbs is the truth, even empty
        std::string                 m_BodyBone      = {};                 // Custom: the bone that moves when the feet stay planted (the hips); empty: none
        std::vector<limb>           m_Limbs         = {};
        std::vector<std::string>    m_IKExclude     = {};                 // R203: bones the full-body IK leaves still (by bone name); every other bone may turn
        std::string                 m_LimbsFrom     = {};                 // where the rows came from: "xLION IK for Humans v1", "Try your best (guessed)", "modified from ..."; empty: typed by you
        joint_profile               m_JointProfile  = joint_profile::HUMANOID_V2;   // pinned by version: a newer preset never changes this skeleton by itself (it is always saved: a descriptor that saved v1 stays v1; one saved before limits existed never chose and takes the current default)
        std::vector<joint_override> m_JointOverrides = {};
        std::vector<xproperty::sprop::container::prop> m_Unknown;  // (not a property) values read that this build does not know: written back as they were
        std::vector<pose_check>     m_PoseChecks     = {};     // editor only: the saved test poses (re-run after every limit edit)

        joint_override* findJointOverride(std::string_view Bone) noexcept { for (auto& J : m_JointOverrides) if (J.m_BoneName == Bone) return &J; return nullptr; }

        static int Depth(const bone& B) noexcept
        {
            int d = 0;
            for (auto& C : B.m_Bones) d = std::max(d, Depth(C));
            return d + 1;
        }

        // The tree as a flat pre-order table: parent index and every field of a bone (xproperty builds each path in a 256 char buffer)
        static xerr StreamCompactTree(xtextfile::stream& File, bone& Tree, bool bLegacyColumns) noexcept
        {
            struct row { int m_Parent; bone m_Bone; };
            std::vector<row> Rows;
            if (!File.isReading())
            {
                const auto Flatten = [&](auto&& Self, const bone& B, int Parent) -> void
                {
                    const int Me = static_cast<int>(Rows.size());
                    Rows.push_back({ Parent, B });
                    Rows.back().m_Bone.m_Bones.clear();
                    for (auto& C : B.m_Bones) Self(Self, C, Me);
                };
                Flatten(Flatten, Tree, -1);
            }

            if (auto Err = File.Record("BoneOverrides"
                , [&](std::size_t& Count, xerr&) { if (File.isReading()) Rows.resize(Count); else Count = Rows.size(); }
                , [&](std::size_t i, xerr& Err)
                {
                    auto& B     = Rows[i].m_Bone;
                    float Legacy[9] = {}; int LegacyLock = 0;
                    int   Type  = static_cast<int>(B.m_Type), Expose = B.m_bExpose, Delete = B.m_bDeleteBone ? 1 : B.m_bKeepBone ? 2 : 0;     // (Delete column: 0 the rules decide, 1 deleted by the user, 2 kept by the user)
                    false
                    || (Err = File.Field("Parent",   Rows[i].m_Parent))
                    || (Err = File.Field("Name",     B.m_Name))
                    || (Err = File.Field("Rename",   B.m_Rename))
                    || (Err = File.Field("Type",     Type))
                    || (Err = File.Field("Expose",   Expose))
                    || (Err = File.Field("Delete",   Delete))
                    || (Err = File.Field("LOD",      B.m_LODLevel))
                    || (bLegacyColumns && ((Err = File.Field("Scale",    Legacy[0], Legacy[1], Legacy[2]))        // the per-bone Transform of descriptors before 1.1: read and dropped
                                        || (Err = File.Field("Rotation", Legacy[3], Legacy[4], Legacy[5]))
                                        || (Err = File.Field("Position", Legacy[6], Legacy[7], Legacy[8]))
                                        || (Err = File.Field("Lock",     LegacyLock))));
                    B.m_Type = static_cast<bone_type>(Type); B.m_bExpose = Expose != 0; B.m_bDeleteBone = Delete == 1; B.m_bKeepBone = Delete == 2;
                }); Err) return Err;

            // The intents the user set, in their own record (only the bones off AUTO): a descriptor saved before intents existed has none
            {
                struct intent_row { int m_Row; int m_Intent; };
                std::vector<intent_row> Intents;
                if (!File.isReading())
                    for (std::size_t i = 0; i < Rows.size(); ++i)
                        if (Rows[i].m_Bone.m_Intent != bone_intent::AUTO) Intents.push_back({ static_cast<int>(i), static_cast<int>(Rows[i].m_Bone.m_Intent) });
                const bool bRead = File.isReading() && !File.isEOF() && File.getRecordName() == std::string_view("BoneIntents");
                if (!File.isReading() ? !Intents.empty() : bRead)
                {
                    if (auto Err = File.Record("BoneIntents"
                        , [&](std::size_t& Count, xerr&) { if (File.isReading()) Intents.resize(Count); else Count = Intents.size(); }
                        , [&](std::size_t i, xerr& Err) { false || (Err = File.Field("Row", Intents[i].m_Row)) || (Err = File.Field("Intent", Intents[i].m_Intent)); }); Err) return Err;
                    if (File.isReading())
                        for (auto& E : Intents)
                            if (E.m_Row >= 0 && E.m_Row < static_cast<int>(Rows.size())) Rows[E.m_Row].m_Bone.m_Intent = static_cast<bone_intent>(E.m_Intent);
                }
            }

            if (File.isReading())
            {
                for (int i = static_cast<int>(Rows.size()) - 1; i > 0; --i)    // pre-order: a child always comes after its parent
                    Rows[Rows[i].m_Parent].m_Bone.m_Bones.insert(Rows[Rows[i].m_Parent].m_Bone.m_Bones.begin(), std::move(Rows[i].m_Bone));
                if (!Rows.empty()) Tree = std::move(Rows[0].m_Bone);
            }
            return {};
        }

        xerr Serialize(bool isReading, std::wstring_view FileName, xproperty::settings::context& Context) noexcept override
        {
            xtextfile::stream Stream;
            if (auto Err = Stream.Open(isReading, FileName, xtextfile::file_type::TEXT); Err) return Err;
            if (!isReading) m_Version.m_Minor = 1;     // 1.1: a bone has no Transform of its own (nothing ever read it)
            if (auto Err = m_Version.SerializeVersion(Stream); Err) return Err;

            bone Tree;
            if (isReading) m_bCompactTree = false;
            else
            {
                m_bCompactTree = Depth(m_RootBone) > details::compact_depth_v;
                if (m_bCompactTree) std::swap(Tree, m_RootBone);
            }
            // a value this build does not know (a field a newer editor added) is kept and written back, never dropped: an older binary rewrites
            // this file too (the Skin compiler emits the skeleton of an imported character) - it dropped the IK tests' poses (Tomas 2026-11-30)
            if (isReading) m_Unknown.clear();
            auto Err = xproperty::sprop::serializer::Stream<xproperty::settings::atomic_types_tuple>(Stream, this, *xproperty::getObject(*this), Context, &m_Unknown);
            if (isReading && m_Version.m_Minor < 1)    // a 1.0 bone's Transform is a retired field, not a newer editor's value: dropped, not kept
                std::erase_if(m_Unknown, [](const auto& P) { return P.m_Path.starts_with("Skeleton/RootBone/") && P.m_Path.find("/Transform/") != std::string::npos; });
            if (!isReading && m_bCompactTree) std::swap(Tree, m_RootBone);
            if (Err) return Err;
            return m_bCompactTree ? StreamCompactTree(Stream, m_RootBone, isReading && m_Version.m_Minor < 1) : xerr{};
        }

        XPROPERTY_VDEF
        ( "Skeleton", descriptor
        , obj_member<"ImportAsset",     &descriptor::m_ImportAsset, member_ui<std::wstring>::file_dialog<mesh_filter_v, true, 1> >
        , obj_member<"AnimationAsset",  &descriptor::m_AnimationAsset, member_ui<std::wstring>::file_dialog<mesh_filter_v, true, 1>, member_help<"A file with clips on this skeleton (when the imported file has none): the bones its clips never move become Virtual, the others Bone (Kind Auto)"> >
        , obj_member<"AutoUnits",       &descriptor::m_bAutoUnits, member_help<"Scale the skeleton, its skins and its animations to meters (the engine's unit) before the PreTransform below: by the units the file says (FBX: most are in centimeters; glTF is in meters), or for a file without units a guess from its size. The compile log says what it detected and applied. Off: the PreTransform alone"> >
        , obj_member<"PreTransform",    &descriptor::m_PreTransform >
        , obj_member<"PostTransform",   &descriptor::m_PostTransform, member_help<"Applied to the frozen pose (the rest of the root bone) before the PreTransform, and to the root bone of every frame of every clip of the animations that use this skeleton, in the same way. Use it when the frozen pose and the animations are rotated against the bind pose the skin is bound with (the model was rotated while it was animated). It does not move the bind pose or the skins: those follow the PreTransform only. It is baked in when they compile: no runtime cost.">>
        , obj_member<"AutoKinds",       &descriptor::m_bAutoKinds, member_help<"Bones whose Kind is Auto take the kind worked out from the file's skin weights (Bone, Rig). A Kind you set always wins. Off: Unknown until you set it"> >
        , obj_member<"UnknownBones",    &descriptor::m_UnknownBones, member_enum_span<unknown_bones_v>, member_help<"What Auto does with a bone it cannot classify (no vertices, no children, no clip): keep it Unknown (you pick), take it as a Bone, or delete it. A socket (Expose) is never deleted"> >
        , obj_member<"PreviewSkin",     &descriptor::m_PreviewSkin, member_help<"Editor only (not in the build): the skin drawn under the bones in the Skeleton editor (Joints mode's test shows it deforming), remembered with the skeleton"> >
        , obj_member<"DropUnusedRig",   &descriptor::m_bDropUnusedRig, member_help<"Rig bones (controls) are left out of the runtime skeleton: their children hang off the nearest kept bone (the animation follows the skeleton). The root, sockets and bones with an intent stay"> >
        , obj_member<"RootBone",        &descriptor::m_RootBone >
        , obj_member<"MaskGroups",      &descriptor::m_MaskGroups >
        , obj_member<"CompactTree",     &descriptor::m_bCompactTree, member_flags<flags::DONT_SHOW> >
        , obj_member<"JointLimits",     &descriptor::m_JointLimits,  member_enum_span<joint_limits_mode_v>, member_help<"Off: every joint is free (as before). On: each joint has a limit - its override, else the profile's (through the bone names), else unspecified (free). Read by posing, runtime IK, validation, the nervous system and physics.">>
        , obj_member<"Template",        &descriptor::m_Template, member_enum_span<skeleton_template_v>, member_help<"The skeleton family template: Auto (detect it), None, or a family. It suggests a setup and says what the skeleton is ready for; it changes nothing by itself">>
        , obj_member<"LimbSetup",       &descriptor::m_LimbSetup, member_enum_span<limb_setup_v>, member_flags<flags::DONT_SHOW>, member_help<"Auto: the IK limbs are guessed (bone names, else shape). Custom: the Limbs list below is used as it is - nothing guessed; an empty list means no limb IK">>
        , obj_member<"BodyBone",        &descriptor::m_BodyBone, member_flags<flags::DONT_SHOW>, member_help<"Custom: the bone that moves when the feet stay planted (usually the hips)">>
        , obj_member<"Limbs",           &descriptor::m_Limbs, member_flags<flags::DONT_SHOW>, member_help<"Custom: the IK limbs. Foot IK uses each Plant limb of three bones (thigh -> calf -> foot)">>
        , obj_member<"IKExclude",       &descriptor::m_IKExclude, member_flags<flags::DONT_SHOW>, member_help<"Bones the full-body IK leaves still (the head, the fingers...); every other bone may turn">>
        , obj_member<"LimbsFrom",       &descriptor::m_LimbsFrom, member_flags<flags::DONT_SHOW>, member_help<"Where the limbs came from (a preset, the guess, or modified from one); the rows themselves are what is used">>
        , obj_member<"JointProfile",    &descriptor::m_JointProfile, member_enum_span<joint_profile_v>, member_help<"The preset the joints without an override take, pinned by version.">>
        , obj_member<"JointOverrides",  &descriptor::m_JointOverrides >
        , obj_member<"PoseChecks",      &descriptor::m_PoseChecks, member_help<"Saved test poses (editor only): requests the joint limits must keep allowing; the Constraints panel re-runs them after every limit edit.">>
        )
    };
    XPROPERTY_VREG(descriptor)

    //--------------------------------------------------------------------------------------

    struct factory final : xresource_pipeline::factory_base
    {
        using xresource_pipeline::factory_base::factory_base;

        std::unique_ptr<xresource_pipeline::descriptor::base> CreateDescriptor(void) const noexcept override
        {
            return std::make_unique<descriptor>();
        };

        xresource::type_guid ResourceTypeGUID(void) const noexcept override
        {
            return resource_type_guid_v;
        }

        const char* ResourceTypeName(void) const noexcept override
        {
            return "Skeleton";
        }

        const xproperty::type::object& ResourceXPropertyObject(void) const noexcept override
        {
            return *xproperty::getObjectByType<descriptor>();
        }
    };

    inline static factory g_Factory{};
}
#endif
