#ifndef XSKELETON_BONE_MANIFEST_H
#define XSKELETON_BONE_MANIFEST_H
#pragma once
#include <cstdint>
#include <format>
#include <string>

namespace xskeleton_desc
{
    // Compile-time export for downstream plugins that need to bind data to this skeleton's exact
    // bone layout (e.g. xanim_package.plugin's animation curves, keyed by bone name hash) without
    // reading this plugin's compiled binary. Unlike `details` (the RAW, pre-override import), this
    // is the FINAL, post-merge bone list/order/hashes - exactly what ends up in the compiled
    // xskeleton::skeleton::m_pBones/m_pBoneNames arrays, index for index. Written by the compiler to
    // this resource's own log folder as "AnimPackage.txt" (named after the consumer, matching the
    // convention xmaterial.plugin already uses for its own MaterialInstance.txt export) - see
    // xskeleton_compiler.cpp's onCompile().
    struct bone_manifest
    {
        struct bone_entry
        {
            std::string     m_Name          = {};   // final compiled name (post rename/merge/LOD-sort)
            std::uint32_t   m_NameHash      = {};   // same CRC32 baked into xskeleton::skeleton::name::m_NameHash

            // Same semantics as xskeleton::skeleton::bone::m_iParent (-1 = no parent, topologically
            // sorted so a parent's index is always < its own). A downstream consumer needs this to
            // find THIS skeleton's own root bone directly - the equivalent bone in a raw animation
            // import is often NOT the raw file's own m_iParent==-1 bone (assimp/FBX frequently injects
            // a synthetic "RootNode" wrapper above the real, named root), so guessing from the raw
            // clip's own hierarchy silently picks the wrong bone (or none at all).
            std::int32_t    m_iParent       = -1;

            // Final compiled bind/rest-pose local transform, same fields/units as
            // xskeleton::skeleton::rest::m_RestPose - carried here so downstream consumers (e.g.
            // xanim_package.plugin) can fall back to this skeleton's own rest pose for any bone a
            // given clip doesn't animate, without reading this plugin's compiled binary.
            // Rotation is stored as raw quaternion components (X/Y/Z/W), not xmath::fquat itself -
            // xmath::fquat has no XPROPERTY registration anywhere in this codebase (only fvec2/fvec3/
            // fbbox are bridged, see dependencies/xmath/source/bridge/xmath_to_xproperty.h), matching
            // the same field-by-field convention xskeleton.h's own binary serializer already uses.
            xmath::fvec3    m_RestScale     = {};
            float           m_RestRotX      = {};
            float           m_RestRotY      = {};
            float           m_RestRotZ      = {};
            float           m_RestRotW      = {};
            xmath::fvec3    m_RestPosition  = {};

            XPROPERTY_DEF
            ( "bone_entry", bone_entry
            , obj_member<"Name",         &bone_entry::m_Name,         member_flags<flags::SHOW_READONLY> >
            , obj_member<"NameHash",     &bone_entry::m_NameHash,     member_flags<flags::SHOW_READONLY> >
            , obj_member<"iParent",      &bone_entry::m_iParent,      member_flags<flags::SHOW_READONLY> >
            , obj_member<"RestScale",    &bone_entry::m_RestScale,    member_flags<flags::SHOW_READONLY> >
            , obj_member<"RestRotX",     &bone_entry::m_RestRotX,     member_flags<flags::SHOW_READONLY> >
            , obj_member<"RestRotY",     &bone_entry::m_RestRotY,     member_flags<flags::SHOW_READONLY> >
            , obj_member<"RestRotZ",     &bone_entry::m_RestRotZ,     member_flags<flags::SHOW_READONLY> >
            , obj_member<"RestRotW",     &bone_entry::m_RestRotW,     member_flags<flags::SHOW_READONLY> >
            , obj_member<"RestPosition", &bone_entry::m_RestPosition, member_flags<flags::SHOW_READONLY> >
            )
        };

        // The skeleton's named mask groups (the descriptor's MaskGroups), exported for consumers that reference one by name: an anim
        // package's layer with a SharedMask (layer contract v3). Bone names as compiled; weights 0..1.
        struct mask_bone
        {
            std::string     m_Bone   = {};
            float           m_Weight = 1.0f;
            XPROPERTY_DEF
            ( "mask_bone", mask_bone
            , obj_member<"Bone",   &mask_bone::m_Bone,   member_flags<flags::SHOW_READONLY> >
            , obj_member<"Weight", &mask_bone::m_Weight, member_flags<flags::SHOW_READONLY> >
            )
        };
        struct mask
        {
            std::string             m_Name  = {};
            std::vector<mask_bone>  m_Bones = {};
            XPROPERTY_DEF
            ( "mask", mask
            , obj_member<"Name",  &mask::m_Name,  member_flags<flags::SHOW_READONLY> >
            , obj_member<"Bones", &mask::m_Bones, member_flags<flags::SHOW_READONLY> >
            )
        };
        std::vector<mask>          m_Masks    = {};

        // The skeleton's compiled joint limits (JointLimits On; empty when Off), index i = bone i, the fields of xskeleton::skeleton::joint
        // (the rest rotation is the bone entry's): what an anim package's baked IK keys respect (C59; limits are owned by the skeleton)
        struct joint_entry
        {
            int     m_Type   = 0;                                   // xanimation::joint_type
            int     m_SwingY = 0, m_SwingZ = 0, m_Twist = 0;       // xanimation::axis_motion
            float   m_FrameX = 0, m_FrameY = 0, m_FrameZ = 0, m_FrameW = 1;
            float   m_HingeMin = 0, m_HingeMax = 0;
            float   m_SwingCy = 0, m_SwingCz = 0, m_SwingRy = 0, m_SwingRz = 0;
            float   m_TwistCentre = 0, m_TwistHalf = 0;
            float   m_RelaxedX = 0, m_RelaxedY = 0, m_RelaxedZ = 0, m_RelaxedW = 1;     // the relaxed joint rotation J (C64; identity: the rest)
            float   m_Tone = 1;                                                     // its stiffness scale
            XPROPERTY_DEF
            ( "joint_entry", joint_entry
            , obj_member<"Type",   &joint_entry::m_Type,   member_flags<flags::SHOW_READONLY> >
            , obj_member<"SwingY", &joint_entry::m_SwingY, member_flags<flags::SHOW_READONLY> >
            , obj_member<"SwingZ", &joint_entry::m_SwingZ, member_flags<flags::SHOW_READONLY> >
            , obj_member<"Twist",  &joint_entry::m_Twist,  member_flags<flags::SHOW_READONLY> >
            , obj_member<"FrameX", &joint_entry::m_FrameX, member_flags<flags::SHOW_READONLY> >
            , obj_member<"FrameY", &joint_entry::m_FrameY, member_flags<flags::SHOW_READONLY> >
            , obj_member<"FrameZ", &joint_entry::m_FrameZ, member_flags<flags::SHOW_READONLY> >
            , obj_member<"FrameW", &joint_entry::m_FrameW, member_flags<flags::SHOW_READONLY> >
            , obj_member<"HingeMin", &joint_entry::m_HingeMin, member_flags<flags::SHOW_READONLY> >
            , obj_member<"HingeMax", &joint_entry::m_HingeMax, member_flags<flags::SHOW_READONLY> >
            , obj_member<"SwingCy", &joint_entry::m_SwingCy, member_flags<flags::SHOW_READONLY> >
            , obj_member<"SwingCz", &joint_entry::m_SwingCz, member_flags<flags::SHOW_READONLY> >
            , obj_member<"SwingRy", &joint_entry::m_SwingRy, member_flags<flags::SHOW_READONLY> >
            , obj_member<"SwingRz", &joint_entry::m_SwingRz, member_flags<flags::SHOW_READONLY> >
            , obj_member<"TwistCentre", &joint_entry::m_TwistCentre, member_flags<flags::SHOW_READONLY> >
            , obj_member<"TwistHalf",   &joint_entry::m_TwistHalf,   member_flags<flags::SHOW_READONLY> >
            , obj_member<"RelaxedX",    &joint_entry::m_RelaxedX,    member_flags<flags::SHOW_READONLY> >
            , obj_member<"RelaxedY",    &joint_entry::m_RelaxedY,    member_flags<flags::SHOW_READONLY> >
            , obj_member<"RelaxedZ",    &joint_entry::m_RelaxedZ,    member_flags<flags::SHOW_READONLY> >
            , obj_member<"RelaxedW",    &joint_entry::m_RelaxedW,    member_flags<flags::SHOW_READONLY> >
            , obj_member<"Tone",        &joint_entry::m_Tone,        member_flags<flags::SHOW_READONLY> >
            )
        };
        std::vector<joint_entry>   m_Joints   = {};

        // R203: the bones the full-body IK leaves still (the descriptor's IKExclude, compiled names): an anim package's baked IK keys honour it
        std::vector<std::string>   m_IKExclude = {};

        // The compiled body roles (xanimation::bone_slot per bone, index i = bone i; empty: the skeleton has none): ResolveBodyRig's answer -
        // the guess or the Custom limb list - so an anim package's compiler uses the same legs and arms as the skeleton editor and Play
        std::vector<int>           m_Roles = {};

        std::vector<bone_entry>    m_Bones    = {};   // final compiled bone order - index i matches xskeleton::skeleton::m_pBones[i]
        int                        m_NumBones = 0;

        // The descriptor's own author-time PreTransform (xskeleton_desc::descriptor::m_PreTransform) -
        // exported RAW (scale, Euler degrees, translation - same units/fields as the descriptor's own
        // `transform` struct) rather than baked in, because it needs to be applied to a downstream
        // consumer's OWN animated data, not to anything already in this manifest. The skeleton
        // compiler applies this correction to its root bone's bind pose before anything else runs
        // (see xskeleton_compiler.cpp's ApplyPreTransform) - every bone entry above already reflects
        // that. But xanim_package.plugin imports its OWN, separate raw animation curves, which never
        // pass through this skeleton's import/PreTransform step at all - it needs the raw values here
        // to apply the identical correction to its own animated root bone, or the animated skeleton
        // renders at the pre-correction scale/offset while its rest pose (and every unanimated bone's
        // fallback) is already correct, a visible scale/position mismatch between the two.
        xmath::fvec3               m_PreTransformScale       = xmath::fvec3::fromOne();
        xmath::fvec3               m_PreTransformRotationDeg = xmath::fvec3::fromZero();
        xmath::fvec3               m_PreTransformTranslation = xmath::fvec3::fromZero();

        // The descriptor's PostTransform, the same way: the correction between the frozen pose / the animations and the bind data of the skins. The skeleton applies it
        // (then the PreTransform) to its own frozen pose; a clip's root is in the raw import space, so it takes the same two corrections, this one first. The skins do not
        // take it: they are bound to the bind pose, which the PreTransform alone moves.
        xmath::fvec3               m_PostTransformScale       = xmath::fvec3::fromOne();
        xmath::fvec3               m_PostTransformRotationDeg = xmath::fvec3::fromZero();
        xmath::fvec3               m_PostTransformTranslation = xmath::fvec3::fromZero();

        XPROPERTY_DEF
        ( "bone_manifest", bone_manifest
        , obj_member<"Bones",                     &bone_manifest::m_Bones,                     member_flags<flags::SHOW_READONLY> >
        , obj_member<"NumBones",                  &bone_manifest::m_NumBones,                  member_flags<flags::SHOW_READONLY> >
        , obj_member<"PreTransformScale",         &bone_manifest::m_PreTransformScale,         member_flags<flags::SHOW_READONLY> >
        , obj_member<"PreTransformRotationDeg",   &bone_manifest::m_PreTransformRotationDeg,   member_flags<flags::SHOW_READONLY> >
        , obj_member<"PreTransformTranslation",   &bone_manifest::m_PreTransformTranslation,   member_flags<flags::SHOW_READONLY> >
        , obj_member<"PostTransformScale",        &bone_manifest::m_PostTransformScale,        member_flags<flags::SHOW_READONLY> >
        , obj_member<"PostTransformRotationDeg",  &bone_manifest::m_PostTransformRotationDeg,  member_flags<flags::SHOW_READONLY> >
        , obj_member<"PostTransformTranslation",  &bone_manifest::m_PostTransformTranslation,  member_flags<flags::SHOW_READONLY> >
        , obj_member<"Masks",                     &bone_manifest::m_Masks,                     member_flags<flags::SHOW_READONLY> >
        , obj_member<"Joints",                    &bone_manifest::m_Joints,                    member_flags<flags::SHOW_READONLY> >
        , obj_member<"IKExclude",                 &bone_manifest::m_IKExclude,                 member_flags<flags::SHOW_READONLY> >
        , obj_member<"Roles",                     &bone_manifest::m_Roles,                     member_flags<flags::SHOW_READONLY> >
        )
    };
    XPROPERTY_REG(bone_manifest)
    XPROPERTY_REG2(anim_bone_entry_, bone_manifest::bone_entry)
    XPROPERTY_REG2(anim_mask_bone_, bone_manifest::mask_bone)
    XPROPERTY_REG2(anim_mask_, bone_manifest::mask)
    XPROPERTY_REG2(anim_joint_entry_, bone_manifest::joint_entry)

    // Where a skeleton's compile writes its manifest, relative to the project: what a consumer (a skin, an anim package) registers as one of its
    // m_Dependencies.m_Assets so that it compiles again whenever its skeleton does (a PreTransform edit, a bone change)
    inline std::wstring ManifestRelativePath(std::uint64_t SkeletonInstance) noexcept
    {
        return std::format(L"Cache/Resources/Logs/Skeleton/{:02X}/{:02X}/{:X}.log/AnimPackage.txt", SkeletonInstance & 0xff, (SkeletonInstance & 0xff00) >> 8, SkeletonInstance);
    }
}

#endif
