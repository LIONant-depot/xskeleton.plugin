#ifndef XSKELETON_EDITOR_H
#define XSKELETON_EDITOR_H
#pragma once

// The Skeleton editor: opens a skeleton resource from the asset browser in its own window. The bones are drawn as octahedral wedges (an outline
// and a translucent fill that casts a shadow on the ground); a click in the view, or in the bone hierarchy, selects bones. What the compiler does
// with each bone (a new name, virtual, deleted, exposed as a socket, its LOD, its weight in each mask layer) is edited in the hierarchy or with
// commands, all undoable. Hosts include this header and open editors through xeditor::open_resource_editors.
#include "dependencies/imgui/imgui_internal.h"     // (ImGui::GetCurrentTable: the Kind cell places itself from its column's edges)
#include "source/Tools/Editor/xeditor_descriptor_editor.h"
#include "source/Tools/Editor/xeditor_camera_toolbar.h"
#include "source/Tools/Editor/xeditor_transform_gizmo.h"
#include "xskeleton_bone_tree.h"
#include "source/Tools/Editor/xeditor_scale_reference.h"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_resources.h"
#include "plugins/xskeleton.plugin/source/Editor/xskeleton_editor_scene.h"
#include "plugins/xskeleton.plugin/source/Editor/xskeleton_editor_runtime.h"
#include "plugins/xskeleton.plugin/source/Editor/xskeleton_thumbnail.h"
#include "plugins/xskeleton.plugin/source/xskeleton_descriptor.h"
#include "plugins/xanim_package.plugin/source/xanim_package_xgpu_rsc_loader.h"     // (xrsc::anim_package: the Constraints panel's Animations field)
#include "plugins/xskeleton.plugin/source/xskeleton_joints.h"
#include "dependencies/xAnimation/source/retarget/xanimation_skeleton_family.h"
#include "plugins/xskeleton.plugin/source/Editor/xskeleton_posing_handles.h"
#include "plugins/xskeleton.plugin/source/xskeleton_joint_evidence.h"
#include <filesystem>
#include <array>
#include <set>
#include <sstream>
#include <tuple>

#include <charconv>
#include "plugins/xgeom_skin.plugin/source/Editor/xgeom_skin_editor_under.h"
#include "xskeleton_constraints_props.h"     // the Constraints panel as properties     // the skin under the bones (Test: a bad limit shows as a broken mesh, R174)
#include "xskeleton_ik_props.h"     // the IK tab (R191)
#include "source/Tools/Editor/xeditor_bone_field.h"     // the IK tab picks bones (R194)
#include "source/Tools/Editor/xeditor_pick_cycle.h"     // click again to pick what is behind
#include <functional>
#include <unordered_map>

namespace xskeleton_editor
{
    //--------------------------------------------------------------------------------------------
    // Bone names. The compiled skeleton has only a CRC per bone: names come from the compiler's log of what it imported and from the
    // descriptor, hashed the way the compiler does.
    //--------------------------------------------------------------------------------------------
    inline bool IsVBoneTag(std::string_view Name) noexcept
    {
        constexpr std::string_view Tag = "vbone_";
        if (Name.size() < Tag.size()) return false;
        for (auto i = 0u; i < Tag.size(); ++i)
            if (std::tolower(static_cast<unsigned char>(Name[i])) != Tag[i]) return false;
        return true;
    }

    inline std::string StripVBoneTag(std::string_view Name) noexcept
    {
        return IsVBoneTag(Name) ? std::string(Name.substr(6)) : std::string(Name);
    }

    //--------------------------------------------------------------------------------------------
    // View settings: not part of the resource, not saved
    //--------------------------------------------------------------------------------------------
    static constexpr auto pose_mode_v = std::array
    { xproperty::settings::enum_item("Frozen", pose_mode::FROZEN)
    , xproperty::settings::enum_item("Bind",   pose_mode::BIND)
    };

    struct view_settings
    {
        bool                m_bTestJoints       = false;        // one click to test the joints (= Joints mode), always in view (UX #18)
        pose_mode           m_Pose              = pose_mode::BIND;      // as Unreal (its reference pose is the bind) and Blender show a rig: inside its mesh
        bool                m_bAlwaysShowNames  = false;
        bool                m_bNormalizeSize    = true;         // the view is scaled so the skeleton is about a meter: the grid, depth range and wedge sizes assume a human-sized subject
        render_color_mode   m_ColorMode         = render_color_mode::KIND_RENDER;      // R170: what each bone is, at a glance
        std::string         m_ActiveLayer;                      // the mask layer whose weights the hierarchy shows and Active Layer colouring visualises
        bool                m_bHideRig          = false;        // R170: the bone kinds that can be taken out of the view
        bool                m_bHideVirtual      = false;
        xrsc::geom_skin     m_PreviewSkin       = {};           // editor only: a skin drawn under the bones, posed by the test pose (R174)
        bool                m_bShowSkin         = true;
        std::string         m_KindCounts;                       // (shown: how many bones of each kind)

        XPROPERTY_DEF
        ( "SkeletonView", view_settings
        , obj_member<"TestJoints",          &view_settings::m_bTestJoints, member_flags<flags::DONT_SHOW>, member_help<"Test the constraints: click a bone, drag the orange handle - the skin follows and the joints stop at their limits. Off: the pose goes back (limits stay as edited)">>
        , obj_member<"Pose",                &view_settings::m_Pose, member_enum_span<pose_mode_v> >
        , obj_member<"AlwaysShowNames",     &view_settings::m_bAlwaysShowNames >
        , obj_member<"ResizeSkeletonTo1m",  &view_settings::m_bNormalizeSize >
        , obj_member<"RenderColor",         &view_settings::m_ColorMode, member_enum_span<render_color_mode_v> >
        , obj_member<"ActiveLayer",         &view_settings::m_ActiveLayer, member_help<"The mask layer (by name) whose weights the hierarchy shows; empty shows none.">>
        , obj_member<"BoneKinds",           &view_settings::m_KindCounts, member_flags<flags::SHOW_READONLY>, member_help<"How many bones of each kind (R170): set a bone's Kind in its descriptor entry when Auto gets it wrong">>
        , obj_member<"HideRig",             &view_settings::m_bHideRig, member_help<"Rig bones (controls: no vertices, children) are not drawn">>
        , obj_member<"PreviewSkin",         &view_settings::m_PreviewSkin, member_help<"A skin drawn under the bones and posed with them (Constraints mode's test pose): a limit that breaks the mesh shows. Editor only">>
        , obj_member<"ShowSkin",            &view_settings::m_bShowSkin, member_help<"Draw the PreviewSkin under the bones">>
        , obj_member<"HideVirtual",         &view_settings::m_bHideVirtual, member_help<"Virtual bones (no animation data) are not drawn">>
        )
    };
    XPROPERTY_REG(view_settings)

    // What the skeleton is ready for (TS1): the family template Auto picked, with its evidence, and one line per operation. Read only:
    // templates suggest, the existing systems execute (nothing here changes the skeleton).
    struct setup_status
    {
        std::string m_Template, m_Evidence, m_Body, m_Fingers, m_Mirror, m_Review, m_RootMotion;
        XPROPERTY_DEF
        ( "SkeletonSetup", setup_status
        , obj_member<"Template",   &setup_status::m_Template,   member_flags<flags::SHOW_READONLY>, member_help<"The family Auto recognised (Generic: none matched - the general mapper alone, a normal answer)">>
        , obj_member<"Evidence",   &setup_status::m_Evidence,   member_flags<flags::SHOW_READONLY>, member_help<"What made Auto pick it (or why each family was rejected)">>
        , obj_member<"Body",       &setup_status::m_Body,       member_flags<flags::SHOW_READONLY>, member_help<"Body retarget: every required role found (hips, spine, head, arms, legs)">>
        , obj_member<"Fingers",    &setup_status::m_Fingers,    member_flags<flags::SHOW_READONLY>, member_help<"Finger retarget: the 30 finger joints">>
        , obj_member<"Mirror",     &setup_status::m_Mirror,     member_flags<flags::SHOW_READONLY>, member_help<"Mirroring: every sided role has its partner">>
        , obj_member<"Review",     &setup_status::m_Review,     member_flags<flags::SHOW_READONLY>, member_help<"Axes to check: a knee or elbow straight at rest does not say which way it bends">>
        , obj_member<"RootMotion", &setup_status::m_RootMotion, member_flags<flags::SHOW_READONLY>, member_help<"The motion carrier is a candidate until a clip confirms it - never decided by a name">>
        )
    };
    XPROPERTY_REG(setup_status)

    // The top of the Bone Hierarchy: the template choice (saved in the descriptor through SetTemplate) and, when a template applies (one
    // chosen, or Auto found a family), the Skeleton Setup it suggests - closed until opened
    struct template_panel
    {
        xskeleton_desc::skeleton_template   m_Template = xskeleton_desc::skeleton_template::AUTO;
        setup_status                        m_Setup;
        bool                                m_bApplies = false;
        XPROPERTY_DEF
        ( "SkeletonTemplate", template_panel
        , obj_member<"Template",      &template_panel::m_Template, member_enum_span<xskeleton_desc::skeleton_template_v>, member_help<"Auto (the default) detects the family; None uses no template; or choose one. It suggests a setup and says what the skeleton is ready for - it changes nothing by itself">>
        , obj_member<"SkeletonSetup", &template_panel::m_Setup, member_ui_open<false>, member_dynamic_flags<+[](const template_panel& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.m_bApplies; return F; }>>
        )
    };
    XPROPERTY_REG(template_panel)

    //--------------------------------------------------------------------------------------------
    // Edits of what the compiler does with bones. A bone is named by its raw import name; several are given one per line. Every one snapshots
    // the descriptor first, so undo puts back everything it touched, including the entries it had to create.
    //--------------------------------------------------------------------------------------------
    inline xskeleton_desc::bone* FindBoneOverride(xskeleton_desc::bone& Node, std::string_view Name) noexcept
    {
        if (Node.m_Name == Name) return &Node;
        for (auto& Child : Node.m_Bones)
            if (auto* pFound = FindBoneOverride(Child, Name)) return pFound;
        return nullptr;
    }

    inline const xskeleton_desc::bone* FindBoneOverride(const xskeleton_desc::bone& Node, std::string_view Name) noexcept
    {
        if (Node.m_Name == Name) return &Node;
        for (auto& Child : Node.m_Bones)
            if (auto* pFound = FindBoneOverride(Child, Name)) return pFound;
        return nullptr;
    }

    // Where the compiler looks for an override is by name, wherever it sits in the tree: a new one goes directly under the root
    inline xskeleton_desc::bone& FindOrCreateBoneOverride(xskeleton_desc::descriptor& Descriptor, std::string_view Name) noexcept
    {
        if (auto* pFound = FindBoneOverride(Descriptor.m_RootBone, Name)) return *pFound;
        xskeleton_desc::bone NewOverride;
        NewOverride.m_Name = std::string(Name);
        Descriptor.m_RootBone.m_Bones.push_back(std::move(NewOverride));
        return Descriptor.m_RootBone.m_Bones.back();
    }

    inline const xskeleton_desc::details::bone* FindDetailsBone(const xskeleton_desc::details::bone& Node, std::string_view Name) noexcept
    {
        if (Node.m_Name == Name) return &Node;
        for (auto& Child : Node.m_Children)
            if (auto* pFound = FindDetailsBone(Child, Name)) return pFound;
        return nullptr;
    }

    // The compiler enforces "a bone's LOD is never lower than its parent's" and only warns when the descriptor disagrees: mirrored here, the editor
    // never lets one author something the compiler overrides anyway. The just changed LOD is pushed down the subtree, raising any that is lower.
    inline void ClampDescendantLODs(xskeleton_desc::descriptor& D, const xskeleton_desc::details::bone& Node, int MinLOD) noexcept
    {
        for (auto& Child : Node.m_Children)
        {
            auto& Override = FindOrCreateBoneOverride(D, Child.m_Name);
            if (Override.m_LODLevel < MinLOD) Override.m_LODLevel = MinLOD;
            ClampDescendantLODs(D, Child, Override.m_LODLevel);
        }
    }

    // A bulk edit, unlike the clamp above: every descendant is set to exactly this LOD
    inline void MatchDescendantLODs(xskeleton_desc::descriptor& D, const xskeleton_desc::details::bone& Node, int LOD) noexcept
    {
        for (auto& Child : Node.m_Children)
        {
            FindOrCreateBoneOverride(D, Child.m_Name).m_LODLevel = LOD;
            MatchDescendantLODs(D, Child, LOD);
        }
    }

    // Mask layers are sparse: a bone with no entry has weight 0, and writing 0 removes the entry again
    inline float GetMaskWeight(xskeleton_desc::descriptor& D, int iGroup, std::string_view Bone) noexcept
    {
        if (iGroup < 0 || iGroup >= int(D.m_MaskGroups.size())) return 0.0f;
        for (auto& E : D.m_MaskGroups[iGroup].m_Entries)
            if (E.m_BoneName == Bone) return E.m_Weight;
        return 0.0f;
    }

    inline void SetMaskWeight(xskeleton_desc::descriptor& D, int iGroup, std::string_view Bone, float Weight) noexcept
    {
        if (iGroup < 0 || iGroup >= int(D.m_MaskGroups.size())) return;
        auto& Group = D.m_MaskGroups[iGroup];
        Weight = std::clamp(Weight, 0.0f, 1.0f);
        auto It = std::ranges::find_if(Group.m_Entries, [&](const xskeleton_desc::mask_entry& E) { return E.m_BoneName == Bone; });
        if (It != Group.m_Entries.end()) { if (Weight <= 0.0f) Group.m_Entries.erase(It); else It->m_Weight = Weight; }
        else if (Weight > 0.0f)          Group.m_Entries.push_back({ std::string(Bone), Weight });
    }

    inline void MatchDescendantMaskWeights(xskeleton_desc::descriptor& D, const xskeleton_desc::details::bone& Node, int iGroup, float Weight) noexcept
    {
        for (auto& Child : Node.m_Children)
        {
            SetMaskWeight(D, iGroup, Child.m_Name, Weight);
            MatchDescendantMaskWeights(D, Child, iGroup, Weight);
        }
    }

    inline std::vector<std::string> SplitLines(const std::string& Text) noexcept
    {
        std::vector<std::string> Out;
        std::size_t Start = 0;
        while (Start <= Text.size())
        {
            const auto End = Text.find('\n', Start);
            const auto Line = Text.substr(Start, End == std::string::npos ? std::string::npos : End - Start);
            if (!Line.empty()) Out.push_back(Line);
            if (End == std::string::npos) break;
            Start = End + 1;
        }
        return Out;
    }

    struct edit_cmd : xundo::command_base
    {
        xeditor::descriptor_document&           m_Doc;
        const xskeleton_desc::details&          m_Details;
        const char*                             m_pHelp;

        edit_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details, const char* pName, const char* pHelp) noexcept
            : command_base(System, pName, nullptr), m_Doc(Doc), m_Details(Details), m_pHelp(pHelp) {}

        const char* getCommandHelp() const noexcept override { return m_pHelp; }
        xskeleton_desc::descriptor& Desc() noexcept { return static_cast<xskeleton_desc::descriptor&>(*m_Doc.m_pDescriptor); }

        // The bones the command names: at least one, each one an imported bone (the compiler matches overrides by that name)
        std::string Bones(std::vector<std::string>& Out) noexcept
        {
            std::string Text;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hBones, Text)) return "bad arguments";
            Out = SplitLines(Text);
            if (Out.empty()) return "no bones named";
            for (auto& Name : Out)
                if (!FindDetailsBone(m_Details.m_RootBone, Name)) return std::format("no bone '{}' (compile the skeleton first)", Name);
            return {};
        }

        void BackupCurrenState(xundo::undo_file& File) noexcept override { xeditor::WriteString(File, m_Doc.Snapshot()); }
        void Undo(xundo::undo_file& File) noexcept override               { m_Doc.Restore(xeditor::ReadString(File)); }

        xcmdline::parser::handle m_hBones;
    };

    // SetBone: any of the options for every named bone
    struct set_bone_cmd : edit_cmd
    {
        set_bone_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details) noexcept
            : edit_cmd(System, Doc, Details, "SetBone", "Edits what the compiler does with bones (undoable). Usage: SetBone -Bones \"one raw name per line\" [-Rename \"name\"] [-Virtual true|false] [-Delete true|false] [-Expose true|false] [-LOD level] [-Intent auto|none|motion|facing|lookat|iktarget]")
        { RegisterArguments(); }

        void RegisterArguments() noexcept override
        {
            m_hBones   = m_Parser.addOption("Bones",   "Raw import names, one per line",     true,  1);
            m_hRename  = m_Parser.addOption("Rename",  "The compiled name (empty: none)",     false, 1);
            m_hVirtual = m_Parser.addOption("Virtual", "true: a virtual bone, false: a normal one",   false, 1);
            m_hDelete  = m_Parser.addOption("Delete",  "true: leave the bone out of the skeleton",    false, 1);
            m_hExpose  = m_Parser.addOption("Expose",  "true: the bone is a socket",                  false, 1);
            m_hLOD     = m_Parser.addOption("LOD",     "The highest LOD the bone is active at",       false, 1);
            m_hIntent  = m_Parser.addOption("Intent",  "What the bone is for: auto (from its name), none, motion, facing, lookat, iktarget", false, 1);
            m_hKeep    = m_Parser.addOption("Keep",    "true: keep the bone whatever the skeleton's rules say (DropUnusedRig, UnknownBones Delete); false: the rules decide", false, 1);
            m_hKind    = m_Parser.addOption("Kind",    "What the bone is (R170): unknown (auto), bone, virtual, rig", false, 1);
        }

        static bool ParseIntent(const std::string& Text, xskeleton_desc::bone_intent& Out) noexcept
        {
            using bi = xskeleton_desc::bone_intent;
            static constexpr std::pair<std::string_view, bi> Map[]
            { {"auto", bi::AUTO}, {"none", bi::NONE}, {"motion", bi::MOTION}, {"facing", bi::FACING}, {"lookat", bi::LOOK_AT}, {"iktarget", bi::IK_TARGET} };
            for (auto& [Name, Value] : Map) if (Text == Name) { Out = Value; return true; }
            return false;
        }

        static bool Bool(const std::string& Text, bool& Out) noexcept
        {
            if (Text != "true" && Text != "false") return false;
            Out = Text == "true";
            return true;
        }

        std::string Redo() noexcept override
        {
            if (!m_Doc.isLoaded()) return "SetBone: nothing loaded";
            std::vector<std::string> Names;
            if (auto Err = Bones(Names); !Err.empty()) return "SetBone: " + Err;

            std::string Rename, Virtual, Delete, Expose, LOD, Intent;
            const bool bRename = xeditor::cmd_util::GetArg(m_Parser, m_hRename, Rename), bVirtual = xeditor::cmd_util::GetArg(m_Parser, m_hVirtual, Virtual);
            const bool bDelete = xeditor::cmd_util::GetArg(m_Parser, m_hDelete, Delete), bExpose = xeditor::cmd_util::GetArg(m_Parser, m_hExpose, Expose), bLOD = xeditor::cmd_util::GetArg(m_Parser, m_hLOD, LOD);
            const bool bIntent = xeditor::cmd_util::GetArg(m_Parser, m_hIntent, Intent);
            std::string KindS; const bool bKind = xeditor::cmd_util::GetArg(m_Parser, m_hKind, KindS);
            std::string KeepS; const bool bKeep = xeditor::cmd_util::GetArg(m_Parser, m_hKeep, KeepS);
            if (!bRename && !bVirtual && !bDelete && !bExpose && !bLOD && !bIntent && !bKind && !bKeep) return "SetBone: nothing to change";
            using bk = xskeleton_desc::bone_kind; bk NewKind = bk::AUTO;
            if (bKind) { if (KindS == "unknown" || KindS == "auto") NewKind = bk::AUTO; else if (KindS == "bone") NewKind = bk::REGULAR; else if (KindS == "virtual") NewKind = bk::VIRTUAL; else if (KindS == "rig") NewKind = bk::RIG; else return "SetBone: Kind takes unknown, bone, virtual or rig"; }
            xskeleton_desc::bone_intent NewIntent{};
            if (bIntent && !ParseIntent(Intent, NewIntent)) return "SetBone: Intent takes auto, none, motion, facing, lookat or iktarget";

            bool bV = false, bD = false, bE = false;
            int iLOD = 0;
            bool bK = false;
            if ((bVirtual && !Bool(Virtual, bV)) || (bDelete && !Bool(Delete, bD)) || (bExpose && !Bool(Expose, bE)) || (bKeep && !Bool(KeepS, bK))) return "SetBone: Virtual, Delete, Expose and Keep take true or false";
            if (bLOD && (std::from_chars(LOD.data(), LOD.data() + LOD.size(), iLOD).ec != std::errc() || iLOD < 0)) return "SetBone: LOD takes a level from 0";

            auto& D = Desc();
            for (auto& Name : Names)
            {
                auto& B = FindOrCreateBoneOverride(D, Name);
                if (bRename)  B.m_Rename      = Rename;
                if (bVirtual) B.m_Type        = bV ? xskeleton_desc::bone_type::VIRTUAL : xskeleton_desc::bone_type::NORMAL;
                if (bDelete)  { B.m_bDeleteBone = bD; if (bD) B.m_bKeepBone = false; }      // (Delete and Keep are one choice: the last one made wins)
                if (bKeep)    { B.m_bKeepBone = bK; if (bK) B.m_bDeleteBone = false; }
                if (bExpose)  B.m_bExpose     = bE;
                if (bIntent)  B.m_Intent      = NewIntent;
                if (bKind)    B.m_Kind        = NewKind;
                if (bLOD)
                {
                    B.m_LODLevel = iLOD;
                    if (auto* pNode = FindDetailsBone(m_Details.m_RootBone, Name)) ClampDescendantLODs(D, *pNode, iLOD);
                }
            }
            m_Doc.m_bDirty = true;
            return {};
        }

        xcmdline::parser::handle m_hRename, m_hVirtual, m_hDelete, m_hExpose, m_hLOD, m_hIntent, m_hKind, m_hKeep;
    };

    // MatchLOD: every descendant of the named bones gets exactly the bone's own LOD
    struct match_lod_cmd : edit_cmd
    {
        match_lod_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details) noexcept
            : edit_cmd(System, Doc, Details, "MatchLOD", "Gives every descendant of the bones the bone's own LOD (undoable). Usage: MatchLOD -Bones \"one raw name per line\"")
        { RegisterArguments(); }
        void RegisterArguments() noexcept override { m_hBones = m_Parser.addOption("Bones", "Raw import names, one per line", true, 1); }

        std::string Redo() noexcept override
        {
            if (!m_Doc.isLoaded()) return "MatchLOD: nothing loaded";
            std::vector<std::string> Names;
            if (auto Err = Bones(Names); !Err.empty()) return "MatchLOD: " + Err;
            auto& D = Desc();
            for (auto& Name : Names)
            {
                const auto* pOverride = FindBoneOverride(D.m_RootBone, Name);
                if (auto* pNode = FindDetailsBone(m_Details.m_RootBone, Name)) MatchDescendantLODs(D, *pNode, pOverride ? pOverride->m_LODLevel : 0);
            }
            m_Doc.m_bDirty = true;
            return {};
        }
    };

    // Mask layers (restored from the E23 skeleton editor, lost in the port): add, remove, rename - each one undo step
    struct mask_layer_cmd : edit_cmd
    {
        enum class op { ADD, REMOVE, RENAME } m_Op;
        xcmdline::parser::handle m_hLayer, m_hTo;
        mask_layer_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details, op Op) noexcept
            : edit_cmd(System, Doc, Details, Op == op::ADD ? "AddMaskLayer" : Op == op::REMOVE ? "RemoveMaskLayer" : "RenameMaskLayer"
                      , Op == op::ADD ? "Adds a mask layer (undoable). Usage: AddMaskLayer [-Layer \"name\"] (no name: Layer1, Layer2...)"
                      : Op == op::REMOVE ? "Removes a mask layer and its weights (undoable). Usage: RemoveMaskLayer -Layer \"name\""
                      : "Renames a mask layer (undoable). Usage: RenameMaskLayer -Layer \"old\" -To \"new\""), m_Op(Op)
        { RegisterArguments(); }
        void RegisterArguments() noexcept override
        {
            m_hLayer = m_Parser.addOption("Layer", "The mask layer's name", m_Op != op::ADD, 1);
            if (m_Op == op::RENAME) m_hTo = m_Parser.addOption("To", "The new name", true, 1);
        }
        const char* OpName() const noexcept { return m_Op == op::ADD ? "AddMaskLayer" : m_Op == op::REMOVE ? "RemoveMaskLayer" : "RenameMaskLayer"; }
        std::string Redo() noexcept override
        {
            if (!m_Doc.isLoaded()) return std::string(OpName()) + ": nothing loaded";
            auto& D = Desc(); std::string Layer, To;
            xeditor::cmd_util::GetArg(m_Parser, m_hLayer, Layer);
            if (m_Op == op::ADD)
            {
                if (Layer.empty()) for (int n = 1; ; ++n) { Layer = std::format("Layer{}", n); if (D.findMaskGroup(Layer) < 0) break; }
                if (D.findMaskGroup(Layer) >= 0) return std::format("AddMaskLayer: '{}' exists", Layer);
                D.m_MaskGroups.push_back({ .m_Name = Layer });
            }
            else
            {
                const int i = D.findMaskGroup(Layer);
                if (i < 0) return std::format("{}: no mask layer '{}'", OpName(), Layer);
                if (m_Op == op::REMOVE) D.m_MaskGroups.erase(D.m_MaskGroups.begin() + i);
                else
                {
                    if (!xeditor::cmd_util::GetArg(m_Parser, m_hTo, To) || To.empty()) return "RenameMaskLayer: -To needs a name";
                    if (D.findMaskGroup(To) >= 0) return std::format("RenameMaskLayer: '{}' exists", To);
                    D.m_MaskGroups[i].m_Name = To;
                }
            }
            m_Doc.m_bDirty = true;
            return {};
        }
    };

    // SetTemplate: the skeleton family template (Auto, None or a family by name)
    struct set_template_cmd : edit_cmd
    {
        xcmdline::parser::handle m_hTemplate;
        set_template_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details) noexcept
            : edit_cmd(System, Doc, Details, "SetTemplate", "Sets the skeleton family template (undoable). Usage: SetTemplate -Template \"Auto\" | \"None\" | \"UE5 Mannequin\" | \"Mixamo\" | ...")
        { RegisterArguments(); }
        void RegisterArguments() noexcept override { m_hTemplate = m_Parser.addOption("Template", "Auto, None or a family name", true, 1); }
        std::string Redo() noexcept override
        {
            if (!m_Doc.isLoaded()) return "SetTemplate: nothing loaded";
            std::string T; if (!xeditor::cmd_util::GetArg(m_Parser, m_hTemplate, T)) return "SetTemplate: bad arguments";
            for (const auto& I : xskeleton_desc::skeleton_template_v) if (xstrtool::findI(I.m_pName, T) == 0 && std::string_view(I.m_pName).size() == T.size()) { Desc().m_Template = static_cast<xskeleton_desc::skeleton_template>(I.m_Value); m_Doc.m_bDirty = true; return {}; }
            std::string All; for (const auto& I : xskeleton_desc::skeleton_template_v) All += std::string(All.empty() ? "" : ", ") + I.m_pName;
            return "SetTemplate: no template '" + T + "' (" + All + ")";
        }
    };

    // SetLimbs (R187/R188/R191): the IK limbs as one undo step - the IK tab and the console. Each limb line: Name|Start|End|Plant, Reach, Tail, Ear or None
    struct set_limbs_cmd : edit_cmd
    {
        xcmdline::parser::handle m_hSetup, m_hBody, m_hLimbs, m_hFrom;
        set_limbs_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details) noexcept
            : edit_cmd(System, Doc, Details, "SetLimbs", "Sets the IK limbs (undoable). Usage: SetLimbs -Setup Auto|Custom [-Body \"hips bone\"] [-Limbs \"Name|Start|End|Use, one limb per line; Use: Plant, Reach, Tail, Ear or None\"] [-From \"preset name\"]")
        { RegisterArguments(); }
        void RegisterArguments() noexcept override
        {
            m_hSetup = m_Parser.addOption("Setup", "Auto (guessed) or Custom (the list)", true, 1);
            m_hBody  = m_Parser.addOption("Body", "the bone that moves when the feet stay planted (left out: as it was; legs without one are not used)", false, 1);
            m_hLimbs = m_Parser.addOption("Limbs", "one limb per line (or ';' between them): Name|Start|End|Plant, Reach, Tail, Ear or None", false, 1);
            m_hFrom  = m_Parser.addOption("From", "where the rows came from (a preset name); empty: typed by you", false, 1);
        }
        std::string Redo() noexcept override
        {
            if (!m_Doc.isLoaded()) return "SetLimbs: nothing loaded";
            std::string Setup, Body, Text, From;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hSetup, Setup)) return "SetLimbs: bad arguments";
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hBody, Body)) Body = Desc().m_BodyBone;      // (left out: as it was)
            (void)xeditor::cmd_util::GetArg(m_Parser, m_hLimbs, Text);
            std::ranges::replace(Text, ';', '\n');       // (';' also ends a limb: a console line cannot carry a newline)
            (void)xeditor::cmd_util::GetArg(m_Parser, m_hFrom, From);
            xskeleton_desc::limb_setup S;
            if (xstrtool::findI(Setup, "auto") == 0) S = xskeleton_desc::limb_setup::AUTO; else if (xstrtool::findI(Setup, "custom") == 0) S = xskeleton_desc::limb_setup::CUSTOM; else return "SetLimbs: -Setup is Auto or Custom";
            std::vector<xskeleton_desc::limb> L;
            for (const auto& Line : SplitLines(Text))
            {
                std::vector<std::string> F; std::size_t a = 0;
                for (std::size_t b; (b = Line.find('|', a)) != std::string::npos; a = b + 1) F.push_back(Line.substr(a, b - a));
                F.push_back(Line.substr(a));
                if (F.size() != 4) return std::format("SetLimbs: '{}' is not Name|Start|End|Use", Line);
                xskeleton_desc::limb E{ .m_Name = F[0], .m_Start = F[1], .m_End = F[2] };
                bool bUse = false;
                for (const auto& I : xskeleton_desc::limb_use_v) if (xstrtool::findI(I.m_pName, F[3]) == 0 && std::string_view(I.m_pName).size() == F[3].size()) { E.m_Use = static_cast<xskeleton_desc::limb_use>(I.m_Value); bUse = true; }
                if (!bUse) return std::format("SetLimbs: '{}' is not Plant, Reach, Tail, Ear or None", F[3]);
                L.push_back(std::move(E));
            }
            Desc().m_LimbSetup = S; Desc().m_BodyBone = Body; Desc().m_Limbs = std::move(L); Desc().m_LimbsFrom = From;
            return {};
        }
    };

    // SetIKExclude (R203): a bone in or out of the full-body IK, one undo step - the IK column's icon, the IK menu and the console
    struct set_ik_exclude_cmd : edit_cmd
    {
        xcmdline::parser::handle m_hBone, m_hExclude;
        set_ik_exclude_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details) noexcept
            : edit_cmd(System, Doc, Details, "SetIKExclude", "A bone in or out of the full-body IK (undoable). Usage: SetIKExclude -Bone \"bone name\" -Exclude 1|0")
        { RegisterArguments(); }
        void RegisterArguments() noexcept override
        {
            m_hBone    = m_Parser.addOption("Bone", "the bone's name", true, 1);
            m_hExclude = m_Parser.addOption("Exclude", "1: the IK leaves it still; 0: it may turn (the default)", true, 1);
        }
        std::string Redo() noexcept override
        {
            if (!m_Doc.isLoaded()) return "SetIKExclude: nothing loaded";
            std::string Bone, Ex;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hBone, Bone) || !xeditor::cmd_util::GetArg(m_Parser, m_hExclude, Ex) || Bone.empty()) return "SetIKExclude: bad arguments";
            if (Ex != "0" && Ex != "1") return "SetIKExclude: -Exclude is 1 or 0";
            auto& V = Desc().m_IKExclude;
            std::erase(V, Bone);
            if (Ex == "1") V.push_back(Bone);
            return {};
        }
    };

    // SetMaskWeight: the weight of bones in a mask layer, optionally down their whole subtrees
    struct set_mask_weight_cmd : edit_cmd
    {
        set_mask_weight_cmd(xundo::system& System, xeditor::descriptor_document& Doc, const xskeleton_desc::details& Details) noexcept
            : edit_cmd(System, Doc, Details, "SetMaskWeight", "Sets the weight (0 to 1) of bones in a mask layer (undoable). Usage: SetMaskWeight -Layer \"name\" -Bones \"one raw name per line\" -Weight w [-Children true]")
        { RegisterArguments(); }
        void RegisterArguments() noexcept override
        {
            m_hLayer    = m_Parser.addOption("Layer",    "The mask layer's name",             true,  1);
            m_hBones    = m_Parser.addOption("Bones",    "Raw import names, one per line",     true,  1);
            m_hWeight   = m_Parser.addOption("Weight",   "0 to 1",                                     true,  1);
            m_hChildren = m_Parser.addOption("Children", "true: their descendants get it too",         false, 1);
        }

        std::string Redo() noexcept override
        {
            if (!m_Doc.isLoaded()) return "SetMaskWeight: nothing loaded";
            std::vector<std::string> Names;
            if (auto Err = Bones(Names); !Err.empty()) return "SetMaskWeight: " + Err;

            std::string Layer, Weight, Children;
            float W = 0;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hLayer, Layer) || !xeditor::cmd_util::GetArg(m_Parser, m_hWeight, Weight)
             || std::from_chars(Weight.data(), Weight.data() + Weight.size(), W).ec != std::errc() || W < 0.0f || W > 1.0f) return "SetMaskWeight: Weight takes a number from 0 to 1";
            auto& D = Desc();
            const int iGroup = D.findMaskGroup(Layer);
            if (iGroup < 0) return std::format("SetMaskWeight: no mask layer '{}'", Layer);
            const bool bChildren = xeditor::cmd_util::GetArg(m_Parser, m_hChildren, Children) && Children == "true";

            for (auto& Name : Names)
            {
                SetMaskWeight(D, iGroup, Name, W);
                if (bChildren) if (auto* pNode = FindDetailsBone(m_Details.m_RootBone, Name)) MatchDescendantMaskWeights(D, *pNode, iGroup, W);
            }
            m_Doc.m_bDirty = true;
            return {};
        }

        xcmdline::parser::handle m_hLayer, m_hWeight, m_hChildren;
    };

    // The scene runtime (the bones' translucent fill and the shadow they cast) now lives in
    // xskeleton_editor_runtime.h - split out so xskeleton_thumbnail.h can use it without a circular
    // include back to this file (see that header's own top comment).

    //--------------------------------------------------------------------------------------------
    // The editor
    //--------------------------------------------------------------------------------------------
    struct session : xeditor::descriptor_editor
    {
        using desc = xskeleton_desc::descriptor;

        struct query_cmd : xundo::query_command_base
        {
            enum class kind { list_bones, select_bones, clear_selection, list_layers, try_limbs };
            session& m_Session; kind m_Kind; const char* m_pHelp;
            query_cmd(xundo::system& System, session& Session, kind Kind, const char* pName, const char* pHelp) noexcept
                : query_command_base(System, pName, nullptr), m_Session(Session), m_Kind(Kind), m_pHelp(pHelp) { RegisterArguments(); }
            const char* getCommandHelp() const noexcept override { return m_pHelp; }
            void RegisterArguments() noexcept override
            {
                if (m_Kind == kind::select_bones)
                {
                    m_hBones = m_Parser.addOption("Bones", "Raw import names, one per line", true, 1);
                    m_hAdd   = m_Parser.addOption("Add",   "true: keep the current selection and add to it", false, 1);
                }
            }
            std::string Query() noexcept override { return m_Session.RunQuery(*this); }
            xcmdline::parser::handle m_hBones, m_hAdd;
        };

        // Joint limits (design v2, J1): the commands every joint edit goes through - the panel, the gizmos and the console alike. An edit
        // (with its mirror and its review invalidation) is one undo step; a no-op leaves none; editing never marks a joint reviewed.
        struct joint_cmd : xundo::query_command_base
        {
            enum class kind { info, set, reset, mirror, review, mode, view, analyze, apply };
            session& m_Session; kind m_Kind; const char* m_pHelp;
            joint_cmd(xundo::system& System, session& Session, kind Kind, const char* pName, const char* pHelp) noexcept
                : query_command_base(System, pName, nullptr), m_Session(Session), m_Kind(Kind), m_pHelp(pHelp) { RegisterArguments(); }
            const char* getCommandHelp() const noexcept override { return m_pHelp; }
            void RegisterArguments() noexcept override
            {
                switch (m_Kind)
                {
                case kind::info:   m_hBone = m_Parser.addOption("Bone", "One bone (its compiled name); default: every bone", false, 1); break;
                case kind::mode:   m_hA = m_Parser.addOption("Mode", "On or Off", false, 1); m_hB = m_Parser.addOption("Profile", "The preset the joints without an override take: Humanoid v1, Humanoid v2, Humanoid v3 or None (one undo step; says how many joints change)", false, 1); break;
                case kind::view:
                    m_hA = m_Parser.addOption("On", "1: Joints mode on, 0: off", false, 1); m_hB = m_Parser.addOption("ResetPose", "1: the test pose back to rest", false, 1);
                    m_hC = m_Parser.addOption("Filter",  "Selected, Chain, Attention or All", false, 1);
                    m_hD = m_Parser.addOption("Include", "1: start Include a pose on the selected joint, Ball: make it a ball, Accept, Cancel", false, 1);
                    m_hE = m_Parser.addOption("Frame",   "Confirm, Snap (to the test pose's bend) or a roll in degrees: a pending frame change", false, 1);
                    m_hF = m_Parser.addOption("FrameApply", "Rotate (the range turns with the frame), Keep (the range stays) or Cancel", false, 1);
                    m_hG = m_Parser.addOption("Check", "1: start the guided check of the selected joint; Review: answer yes at its end", false, 1);
                    m_hMirror = m_Parser.addOption("Asym", "the asymmetric-pair question: Overwrite, This or Cancel", false, 1);
                    m_hPull = m_Parser.addOption("Pull", "\"dx dy dz\" metres (model space): the selected joint's effector pulled by that much, as the orange handle's drag (held after)", false, 1);
                    m_hSkinCheck = m_Parser.addOption("SkinCheck", "1: each PreviewSkin bone against its namesake bone as drawn: matched, worst and mean distance (cm)", false, 1);
                    m_hMoved       = m_Parser.addOption("Moved", "1: the bones the test pose turned from where the pull started (degrees, largest first)", false, 1);
                    m_hRotate      = m_Parser.addOption("Rotate", "\"rx ry rz\": degrees about the model's X, Y, Z - the pulled effector asked to turn that much from where it is (the gizmo's Rotate on the held target); 0 clears it", false, 1);
                    m_hPullAxis    = m_Parser.addOption("PullAxis", "Free, X, Y or Z: the pull handle moves only along that model axis (through where the drag started)", false, 1);
                    m_hSaveCheck   = m_Parser.addOption("SaveCheck",   "<name>: the held test (pull, twist, swivel, feet, pins) saved in the skeleton; re-run after every limit edit", false, 1);
                    m_hDeleteCheck = m_Parser.addOption("DeleteCheck", "<name>", false, 1);
                    m_hAddPose     = m_Parser.addOption("AddPose",     "<test name>: the held pull becomes that test's next pose", false, 1);
                    m_hSavePose    = m_Parser.addOption("SavePose",    "\"<test name>|<pose number>\": that pose becomes the held pull", false, 1);
                    m_hDeletePose  = m_Parser.addOption("DeletePose",  "\"<test name>|<pose number>\"", false, 1);
                    m_hNextCheck   = m_Parser.addOption("NextCheck",   "1: the next saved test shown (one per call, round the list); says pass / fail", false, 1);
                    m_hRunChecks   = m_Parser.addOption("RunChecks",   "1: run every saved test pose now; says pass / fail each", false, 1);
                    m_hLoadCheck   = m_Parser.addOption("LoadCheck",   "<name>: that saved test becomes the held test (shown)", false, 1);
                    m_hPin   = m_Parser.addOption("Pin", "\"<bone> [Both|Position|Rotation]\": that bone holds where it is now while anything else is pulled (the body moves around it)", false, 1);
                    m_hUnpin = m_Parser.addOption("Unpin", "<bone> or All", false, 1);
                    m_hSwivel = m_Parser.addOption("Swivel", "\"dx dy dz\" metres (model space): the elbow/knee (the selected bone's joint) dragged by that much while the hand holds - the limb swings about its line; 0: no swivel", false, 1);
                    m_hI = m_Parser.addOption("PullTwist", "degrees: the pull handle's twist about the limb (its ring; the hand joins the chain, the rest flows up); 0: position only", false, 1);
                    m_hH = m_Parser.addOption("PlantFeet", "1: a pull moves the whole body with both feet held where they are (hips free); 0: the pulled bone and two above it", false, 1);
                    break;
                case kind::set:
                    m_hBone = m_Parser.addOption("Bone",     "The bone (its compiled name)", true, 1);
                    m_hA    = m_Parser.addOption("Geometry", "Free, Fixed, Hinge or Ball", false, 1);
                    m_hB    = m_Parser.addOption("Hinge",    "\"min max\" degrees about the frame's z", false, 1);
                    m_hC    = m_Parser.addOption("Swing",    "\"centre_y centre_z radius_y radius_z\" degrees", false, 1);
                    m_hD    = m_Parser.addOption("Twist",    "\"centre half\" degrees", false, 1);
                    m_hE    = m_Parser.addOption("Axes",     "\"swing_y swing_z twist\": each Free, Limited or Locked", false, 1);
                    m_hF    = m_Parser.addOption("Frame",    "\"x y z w\" (the joint frame in the bone's frame) or Suggested", false, 1);
                    m_hG    = m_Parser.addOption("Source",   "Custom (default), Fitted or Preset", false, 1);
                    m_hH    = m_Parser.addOption("Relaxed",  "\"swing_y swing_z twist\" degrees: the relaxed pose (a hinge: its angle is the z); 0 0 0 = the rest", false, 1);
                    m_hI    = m_Parser.addOption("Tone",     "how strongly it returns to the relaxed pose (x the body's passive stiffness; 0: none)", false, 1);
                    m_hMirror = m_Parser.addOption("Mirror", "1: the other side's bone gets the mirrored limit in the same step", false, 1);
                    m_hForce  = m_Parser.addOption("Force",  "1: overwrite a reviewed other side that differs", false, 1);
                    break;
                case kind::reset:  m_hBone = m_Parser.addOption("Bone", "The bone", true, 1); m_hMirror = m_Parser.addOption("Mirror", "1: the other side too", false, 1); break;
                case kind::mirror: m_hBone = m_Parser.addOption("Bone", "The bone whose limit goes to the other side", true, 1); m_hForce = m_Parser.addOption("Force", "1: overwrite a reviewed other side that differs", false, 1); break;
                case kind::review: m_hBone = m_Parser.addOption("Bone", "The bone", true, 1); m_hMirror = m_Parser.addOption("Mirror", "1: the other side too", false, 1); m_hG = m_Parser.addOption("By", "User: the Mark reviewed button (default: the console)", false, 1); break;
                case kind::analyze:
                    m_hA = m_Parser.addOption("Packages", "Package guids (hex, space separated) to use; default: every package on this skeleton", false, 1);
                    m_hB = m_Parser.addOption("IncludeReviewed", "1: reviewed joints may grow too (default: protected)", false, 1);
                    m_hBone = m_Parser.addOption("ShowWorst", "A bone of the proposal: its worst frame becomes the test pose", false, 1);
                    break;
                case kind::apply:  m_hA = m_Parser.addOption("Bones", "The proposal's bones to apply (space separated); default: every selected row", false, 1); break;
                }
            }
            std::string Query() noexcept override { return m_Session.RunJoint(*this); }
            xcmdline::parser::handle m_hBone, m_hA, m_hB, m_hC, m_hD, m_hE, m_hF, m_hG, m_hH, m_hI, m_hMirror, m_hForce, m_hPull, m_hSkinCheck, m_hSwivel, m_hPin, m_hUnpin, m_hSaveCheck, m_hDeleteCheck, m_hRunChecks, m_hLoadCheck, m_hPullAxis, m_hMoved, m_hNextCheck, m_hAddPose, m_hSavePose, m_hDeletePose, m_hRotate;
        };
        joint_cmd                                               m_JointsInfo, m_JointSet, m_JointReset, m_JointMirror, m_JointReview, m_JointLimitsMode, m_JointsView, m_JointAnalyze, m_JointApplyFit;

        // The undo step every joint edit becomes: the joint section before and after, as text (xskeleton_joints::JointState)
        struct joint_edit_cmd : xundo::command_base
        {
            session& m_Session;
            joint_edit_cmd(xundo::system& System, session& Session) noexcept : command_base(System, "JointEdit", nullptr), m_Session(Session) { RegisterArguments(); }
            const char* getCommandHelp() const noexcept override { return "Applies a joint limits edit (undoable; what the Joint* commands record). Usage: JointEdit -Label text -Before state -After state"; }
            void RegisterArguments() noexcept override
            {
                m_hLabel  = m_Parser.addOption("Label",  "What the edit did", true, 1);
                m_hBefore = m_Parser.addOption("Before", "Joint state before", true, 1);
                m_hAfter  = m_Parser.addOption("After",  "Joint state after", true, 1);
            }
            std::string Redo() noexcept override
            {
                std::string After;
                if (!xeditor::cmd_util::GetArg(m_Parser, m_hAfter, After)) return "JointEdit: bad arguments";
                auto* pDesc = m_Session.Desc();
                if (!pDesc) return "JointEdit: nothing loaded";
                if (!xskeleton_joints::ApplyJointState(*pDesc, After)) return "JointEdit: unreadable state";
                m_Session.m_Document.m_bDirty = true;
                return {};
            }
            void BackupCurrenState(xundo::undo_file& File) noexcept override { std::string Before; xeditor::cmd_util::GetArg(m_Parser, m_hBefore, Before); xeditor::WriteString(File, Before); }
            void Undo(xundo::undo_file& File) noexcept override
            {
                const std::string Before = xeditor::ReadString(File);
                if (auto* pDesc = m_Session.Desc()) { xskeleton_joints::ApplyJointState(*pDesc, Before); m_Session.m_Document.m_bDirty = true; }
            }
            xcmdline::parser::handle m_hLabel, m_hBefore, m_hAfter;
        };
        joint_edit_cmd                                          m_JointEdit;

        xskeleton_desc::details                                 m_Details;              // the imported hierarchy, from the compiler's log
        set_bone_cmd                                            m_SetBone;
        set_template_cmd                                        m_SetTemplate;
        set_limbs_cmd                                           m_SetLimbs;
        set_ik_exclude_cmd                                      m_SetIKExclude;
        xeditor::inspector_panel                                m_IKInspector{ "IK" };
        ik_props                                                m_IK;
        std::vector<std::string>                                m_IKBones;      // the bone names the IK tab's pickers list (hierarchy order)
        std::vector<std::uint32_t>                              m_IKColors;     // per bone: its limb's colour, the body bone's, grey for the others (R195)
        std::vector<std::string>                                m_IKRole;       // per bone: what it is to IK (the Bone Hierarchy's IK column)
        std::function<void(xproperty::inspector&, const xproperty::type::object&, void*, std::string_view, const xproperty::any&, bool&)> m_OnIKBone;
        mask_layer_cmd                                          m_AddMaskLayer, m_RemoveMaskLayer, m_RenameMaskLayer;
        match_lod_cmd                                           m_MatchLOD;
        set_mask_weight_cmd                                     m_SetMaskWeight;
        xeditor::set_preview_cmd<view_settings>                 m_SetPreview;
        xeditor::list_preview_cmd<view_settings>                m_ListPreview;
        query_cmd                                               m_ListBones, m_SelectBones, m_ClearSelection, m_ListLayers, m_TryLimbs;

        int                                                     m_nBonesToFront = 0;        // frames until the bone list comes to the front (each panel of an editor just opened takes it as it appears)
        runtime                                                 m_Scene;
        xeditor::camera_toolbar                                 m_CameraToolbar;
        xeditor::transform_gizmo::state                         m_Gizmo;                    // the Move / Rotate / Scale gizmo of the view: the descriptor's PreTransform
        xeditor::transform_gizmo::actions                       m_GizmoActions{ m_Gizmo };  // its keys (Preview/ToolMove...)
        xeditor::transform_gizmo::pre                           m_Compiled;                 // the PreTransform the loaded skeleton was compiled with: the view shows the one being edited against it
        xeditor::transform_gizmo::pre                           m_CompiledPost;             // and its PostTransform
        void RegisterActions(ximgui::actions::context& Ctx) noexcept override { Ctx.Scope(m_GizmoActions, "Preview"); }
        xeditor::camera_cmds                                    m_CameraCmds;
        view_settings                                           m_Settings;
        xeditor::inspector_panel                                m_SettingsInspector{ "Skeleton View" };
        xeditor::inspector_panel                                m_TestInspector{ "Test pose" };     // the left panel's Constraints / IK item (R197: debug lives on the left)
        xeditor::inspector_panel                                m_ConstraintsInspector{ "Joint Limits" };
        xeditor::inspector_panel                                m_SetupInspector{ "Skeleton Template" };
        template_panel                                          m_TemplateUI;
        bool                                                    m_bTemplateStale = false;
        char                                                    m_LayerName[128] = {};
        std::string                                             m_LayerNameFor;
        setup_status&                                         m_Setup = m_TemplateUI.m_Setup;
        constraints_props                                       m_CProps;                   // (filled each frame, drawn by the inspector, read back: SyncConstraints / ApplyConstraints)
        bool                                                    m_bCPCommitted = false;     // (no field is being edited: edits are applied when they end, not while dragging)

        xrsc::skeleton                                          m_Ref;
        std::string                                             m_ErrorMessage;
        std::unordered_map<std::uint32_t, std::string>          m_Names, m_RawNames;    // by CRC of the display name: the name, and the raw import name it came from
        std::vector<bone_world>                                 m_WorldFrozen, m_WorldBind, m_Scaled;
        xeditor::pick_cycle                                     m_PickCycle;        // click again without moving: the bone behind (Tomas 2026-11-30: the root ball hid the feet)
        std::vector<int>                                        m_PickHits;         // the bones under the mouse, nearest first
        xmath::fvec3                                            m_ShadowCenter{};       // the bones as drawn this frame: what the shadow fits
        float                                                   m_ShadowRadius = 1.0f;
        std::vector<bool>                                       m_IsTwist;
        std::vector<std::uint8_t>                               m_Kinds;        // per bone, resolved_kind (R170)

        // R170: the user's Kind, else from the compiled skeleton: virtual/socket flags; with skin data (an inverse bind that is not identity
        // = the mesh is skinned to it): skinned, or a bone with skinned bones under it (a forearm whose twist bones carry its weight) is body
        // too; else Rig when it has children, Socket at a chain's end; no skin data at all: Unknown. Whether a skinned bone is animated
        // (Regular) or not (Virtual) needs an animation. ponytail: animation data not read yet - skinned stays SKINNED until it is.
        void ResolveKinds(const xskeleton::skeleton& Skeleton, const xskeleton_desc::descriptor* pDesc) noexcept
        {
            const auto Bones = Skeleton.getBones(); const int n = int(Bones.size());
            std::unordered_map<std::string_view, std::string_view> Auto;     // (raw name -> the compiler's automatic kind, from the details)
            if (pDesc && pDesc->m_bAutoKinds)
                for (std::size_t k = 0; k < m_Details.m_BoneList.size() && k < m_Details.m_AutoKinds.size(); ++k) Auto[m_Details.m_BoneList[k]] = m_Details.m_AutoKinds[k];
            m_Kinds.assign(n, std::uint8_t(resolved_kind::UNKNOWN));
            int Count[int(resolved_kind::COUNT)] = {};
            for (int i = 0; i < n; ++i)
            {
                using rk = resolved_kind; rk K = rk::UNKNOWN;
                const xskeleton_desc::bone* pOv = nullptr;
                if (pDesc) if (auto It = m_RawNames.find(Skeleton.getBoneNames()[i].m_NameHash); It != m_RawNames.end()) pOv = FindBoneOverride(pDesc->m_RootBone, It->second);
                if (pOv && pOv->m_Kind != xskeleton_desc::bone_kind::AUTO)
                    K = pOv->m_Kind == xskeleton_desc::bone_kind::REGULAR ? rk::REGULAR : pOv->m_Kind == xskeleton_desc::bone_kind::VIRTUAL ? rk::VIRTUAL : rk::RIG;
                else if (Bones[i].m_Flags.m_bVirtual) K = rk::VIRTUAL;
                else if (auto It = m_RawNames.find(Skeleton.getBoneNames()[i].m_NameHash); It != m_RawNames.end())
                    if (auto A = Auto.find(It->second); A != Auto.end()) K = A->second == "Bone" ? rk::REGULAR : A->second == "Rig" ? rk::RIG : A->second == "Virtual" ? rk::VIRTUAL : rk::UNKNOWN;
                m_Kinds[i] = std::uint8_t(K); ++Count[int(K)];
            }
            m_Settings.m_KindCounts = std::format("{} bones", n);
            for (int k = 0; k < int(resolved_kind::COUNT); ++k) if (Count[k]) m_Settings.m_KindCounts += std::format(", {} {}", Count[k], g_KindNames[k]);
        }
        xmath::fvec3                                            m_Center = xmath::fvec3(0, 0, 0);
        float                                                   m_Radius = 1.0f;
        bool                                                    m_bLastNormalize = true;

        std::set<int>                                           m_Selected;
        xskeleton_editor::bone_tree                             m_BoneTree;             // the shared bone tree (also the Ragdoll editor's): follows the 3D view's hover and selection
        std::vector<xskeleton_editor::bone_tree::row>           m_BoneRows;             // its rows this frame (the source hierarchy)
        std::vector<int>                                        m_BoneRowLOD;           // each row's parent LOD (a lower LOD is what the compiler overrides)
        int                                                     m_iAnchor = -1;
        int                                                     m_iHovered = -1;
        std::string                                             m_RenamingBone, m_RenameBuffer;
        bool                                                    m_bRenameStarted = false;

        std::vector<e19::draw_vert>                             m_Outline, m_Fill;

        // Joints mode (J2): view state only - never saved, never in the undo history
        bool                                                    m_bJointsMode   = false;
        bool                                                    m_bJointSymmetry = true;
        std::string                                             m_JointKey;                 // what m_JointRes was resolved from

        // J4 "Analyze clips": evidence from the packages on this skeleton, and the proposal (never applied by itself)
        struct jfit_source { std::string m_Package; std::wstring m_Path; bool m_bUse = true; bool m_bStale = false; xskeleton_joint_evidence::evidence m_E; };
        struct jfit_row
        {
            int                             m_Bone = -1;
            xanimation::joint_limit         m_New;
            xanimation::joint_fit_report    m_Rep;
            int                             m_nCoverage = 0;            // distinct poses (5 degree cells), not raw frames
            int                             m_iSrc = -1, m_iClip = -1, m_iFrame = -1;     // the worst sample
            bool                            m_bProtected = false;       // reviewed: kept unless "include reviewed"
            bool                            m_bSelected  = true;
            bool                            m_bChanges   = false;       // the proposed limit differs from the current one (off-model samples alone change nothing)
        };
        std::vector<jfit_source>                                m_FitSources;
        std::vector<jfit_row>                                   m_FitRows;
        std::string                                             m_FitKey;               // the joint state + skeleton the proposal was made from
        int                                                     m_FitFrames = 0, m_FitFree = 0;
        bool                                                    m_bFitIncludeReviewed = false, m_bFitOpen = false, m_bFitUseList = false;
        xskeleton_joints::resolution                            m_JointRes;
        std::vector<std::string>                                m_JNames;
        std::vector<std::int32_t>                               m_JParents;
        xanimation::pose                                        m_JRest;
        xanimation::body_ik                                     m_Ik;
        bool                                                    m_bTestPose     = false;    // the sandbox pose: stays after a pull until Reset pose / leaving the mode
        xanimation::pose                                        m_TestPose;
        std::vector<xmath::fquat>                               m_CurR;                     // model rotations of the pose shown (rest or sandbox)
        std::vector<xmath::fvec3>                               m_FrozenView;               // view positions before the sandbox pose
        bool                                                    m_bPulling = false, m_bPullHover = false;
        bool                                                    m_bPullHeld = false, m_bPullResolve = false, m_bTestJointsSeen = false;     // Test -> Adjust -> Retest: the last pull is kept; a limit edit solves it again
        bool                                                    m_bPlantFeet = false;       // a pull moves the whole body, the feet held (the first demo: plan ik_best_balance)
        struct pull_pin { int m_Bone = -1; int m_Mode = 3; xmath::fvec3 m_P{}; xmath::fquat m_R = xmath::fquat::fromIdentity(); };     // (mode: 1 position, 2 rotation, 3 both; model space, where it was pinned)
        std::vector<pull_pin>                                   m_Pins; int m_PinMode = 3; int m_PinHover = -1; std::vector<std::pair<int, ImVec2>> m_PinHeads;     // (m_PinHeads: each pin's head on screen, as last drawn - the JointsView report; (m_PinHover: the pin whose head the mouse is on - a click removes it)
        int                                                     m_PullAxis = 0;     // 0 free (the camera plane), 1 x, 2 y, 3 z: the pull moves along that model axis (the inventory's gap 3)
        struct check_result { bool m_bPass = false; std::string m_Note; std::vector<std::pair<bool, std::string>> m_Poses; };     // (per pose: reached, its note; poses after a miss are not run)
        std::vector<check_result>                               m_CheckRes; bool m_bChecksStale = true; std::string m_CheckJointState;     // (the saved test poses' last run, and the joint state it ran on)      // any body part held while another is pulled (the inventory's gap 2; HumanIK pins T/R/TR)
        bool                                                    m_bSwivel = false, m_bSwiveling = false, m_bSwivelHover = false;     // the elbow/knee handle (the inventory's first gap: every competitor has a pole)
        xmath::fvec3                                            m_SwivelTargetView{}, m_SwivelPlane{};
        bool                                                    m_bPullRot = false;         // a full rotation asked of the pulled effector (the gizmo's Rotate on the held target; item 3, Tomas 2026-12-01)
        xmath::fquat                                            m_PullRot = xmath::fquat::fromIdentity();     // (model space; the twist is not used while it is on)
        float                                                   m_PullTwist = 0;            // the pull handle's twist about the limb (radians; 0: position only) - its ring (Tomas 2026-11-28: "the IK handle has no concept of twisting")
        bool                                                    m_bTwisting = false, m_bTwistHover = false; float m_TwistLastA = 0;
        std::vector<int>                                        m_FeetCache; int m_FeetHips = -1; std::size_t m_FeetFor = 0;     // (the feet found for this skeleton: PullFeet)
        xgeom_skin_editor::skin_under                           m_SkinUnder;
        xrsc::geom_skin                                         m_SkinRef;      // (the PreviewSkin being drawn)
        xrsc::skeleton                                          m_SkinSkelRef;
        std::vector<xmath::fmat4>                               m_SkinRest, m_SrcWorlds, m_SkinWorlds;
        std::vector<xmath::fvec3>                               m_RestP, m_CurP;    // (the test pose's model-space positions against the rest, for the skin)
        std::vector<xmath::fquat>                               m_RestR;
        std::vector<std::pair<int, std::string>>                m_AtLimit;      // (joint, which stop) after the last solve: the joints of the chain at a hard stop
        pose_mode                                               m_PoseBeforeJoints = pose_mode::BIND; bool m_bPoseSaved = false;
        int                                                     m_PullBone = -1, m_PullEff = -1;
        xanimation::pose                                        m_PullBase;
        int                                                     m_NextCheck = 0;           // Next: the saved test it shows next
        xmath::fvec3                                            m_PullPlane{}, m_PullTargetView{};
        xanimation::ik_task_report                              m_PullRep;
        std::string                                             m_PullNote, m_JointMsg;
        float                                                   m_JEdit[8] = {};            // the panel's numeric fields while one is being edited
        int                                                     m_JEditBone = -1;
        ImVec2                                                  m_HandleScreen{};
        // J3: direct handles, Include this pose, frame adjustment, the guided check, filters (view state; edits go through JointSet)
        enum class joint_filter : int { SELECTED, CHAIN, ATTENTION, ALL };
        joint_filter                                            m_JFilter = joint_filter::SELECTED;
        struct joint_handle { int m_Kind; ImVec2 m_Screen; };
        std::vector<joint_handle>                               m_JHandles;                 // the selected joint's handles this frame
        int                                                     m_JHandleHover = -1, m_JDrag = -1;
        bool                                                    m_JDragShift = false;
        xanimation::joint_limit                                 m_JDragStart, m_JPreview;
        ImVec2                                                  m_JDragMouse0{}, m_JDragHandle0{};
        std::string                                             m_JDragTip;
        bool                                                    m_bJAsymPopup = false;      // a mirrored edit met a reviewed, different other side
        std::string                                             m_JAsymMsg, m_JAsymName, m_JAsymArgs;
        bool                                                    m_bJInclude = false, m_bJIncludeBall = false;
        int                                                     m_JIncludeBone = -1;
        xanimation::joint_limit                                 m_JIncludeProposal;
        xanimation::joint_fit_report                            m_JIncludeRep;
        bool                                                    m_bJIncludeValid = false;
        bool                                                    m_bJFramePending = false;   // a frame change waiting for "rotate the envelope" / "keep the envelope"
        int                                                     m_JFrameBone = -1;
        xmath::fquat                                            m_JFrameNew = xmath::fquat::fromIdentity();
        float                                                   m_JFrameRoll = 0;
        float                                                   m_JCheckT = -1;             // the guided check: seconds into it; -1 off, -2 finished (asks)
        int                                                     m_JCheckBone = -1;
        std::string                                             m_JCheckLabel;

        session(xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) noexcept
            : descriptor_editor("Skeleton", Guid, LibraryGuid, pDevice)
            , m_SetBone(m_Undo, m_Document, m_Details), m_SetTemplate(m_Undo, m_Document, m_Details), m_SetLimbs(m_Undo, m_Document, m_Details), m_SetIKExclude(m_Undo, m_Document, m_Details), m_AddMaskLayer(m_Undo, m_Document, m_Details, mask_layer_cmd::op::ADD), m_RemoveMaskLayer(m_Undo, m_Document, m_Details, mask_layer_cmd::op::REMOVE), m_RenameMaskLayer(m_Undo, m_Document, m_Details, mask_layer_cmd::op::RENAME), m_MatchLOD(m_Undo, m_Document, m_Details), m_SetMaskWeight(m_Undo, m_Document, m_Details)
            , m_SetPreview(m_Undo, m_Settings), m_ListPreview(m_Undo, m_Settings)
            , m_CameraCmds(m_Undo, m_Scene.Camera())
            , m_ListBones      (m_Undo, *this, query_cmd::kind::list_bones,      "ListBones",      "Every compiled bone: index, name, raw name, parent, flags, LOD and its override. Usage: ListBones")
            , m_SelectBones    (m_Undo, *this, query_cmd::kind::select_bones,    "SelectBones",    "Selects bones in the view. Usage: SelectBones -Bones \"one raw name per line\" [-Add true]")
            , m_ClearSelection (m_Undo, *this, query_cmd::kind::clear_selection, "ClearSelection", "Selects no bone. Usage: ClearSelection")
            , m_ListLayers     (m_Undo, *this, query_cmd::kind::list_layers,     "ListLayers",     "The mask layers and how many bones each weights. Usage: ListLayers")
            , m_TryLimbs       (m_Undo, *this, query_cmd::kind::try_limbs,       "LimbsTryYourBest", "The IK tab's Try your best (R191): a humanoid by its names gets xLION IK for Humans, any other body the guessed legs; written as Custom limbs (one undo step). Usage: LimbsTryYourBest")
            , m_JointsInfo     (m_Undo, *this, joint_cmd::kind::info,   "JointsInfo",  "Each bone's joint limit as it resolves now (override, preset or unspecified), in degrees, and whether limits are on. Usage: JointsInfo [-Bone name]")
            , m_JointSet       (m_Undo, *this, joint_cmd::kind::set,    "JointSet",    "Sets a bone's joint limit (an override; starts from what it resolves to now). One undo step; a reviewed joint becomes 'needs review'. Usage: JointSet -Bone name [-Geometry Ball] [-Hinge \"min max\"] [-Swing \"cy cz ry rz\"] [-Twist \"centre half\"] [-Axes \"y z twist\"] [-Frame \"x y z w\"|Suggested] [-Source Custom] [-Mirror 1] [-Force 1]")
            , m_JointReset     (m_Undo, *this, joint_cmd::kind::reset,  "JointReset",  "Removes a bone's override: it resolves from the profile again. Usage: JointReset -Bone name [-Mirror 1]")
            , m_JointMirror    (m_Undo, *this, joint_cmd::kind::mirror, "JointMirror", "Gives the bone on the other side the mirror of this bone's limit (frame aware). Refuses to overwrite a reviewed other side that differs unless -Force 1. Usage: JointMirror -Bone name [-Force 1]")
            , m_JointReview    (m_Undo, *this, joint_cmd::kind::review, "JointReview", "Marks a bone's limit reviewed (from the console: recorded as such). Usage: JointReview -Bone name [-Mirror 1]")
            , m_JointLimitsMode(m_Undo, *this, joint_cmd::kind::mode,   "JointLimits", "Turns the skeleton's joint limits on or off (off: every joint free, as before). Usage: JointLimits -Mode On|Off")
            , m_JointAnalyze   (m_Undo, *this, joint_cmd::kind::analyze, "JointAnalyze", "Analyze clips: what the packages on this skeleton do with each joint, against its current limits - a proposal (widen only, reviewed joints protected), never applied by itself. Usage: JointAnalyze [-Packages \"hex ...\"] [-IncludeReviewed 1] [-ShowWorst bone]")
            , m_JointApplyFit  (m_Undo, *this, joint_cmd::kind::apply,  "JointApplyProposal", "Applies the Analyze clips proposal (all selected rows, or -Bones) as ONE undo step; refused when the joints or the skeleton changed since. Usage: JointApplyProposal [-Bones \"a b\"]")
            , m_JointsView     (m_Undo, *this, joint_cmd::kind::view,   "JointsView",  "Joints mode (view only, not saved): on/off, reset the test pose; reports the selected joint, the pull handle's position (window pixels) and the last pull. Usage: JointsView [-On 1|0] [-ResetPose 1]")
            , m_JointEdit      (m_Undo, *this)
        {
            m_SettingsInspector.BindObject(*xproperty::getObjectByType<view_settings>(), &m_Settings);
            m_ConstraintsInspector.BindObject(*xproperty::getObjectByType<constraints_props>(), &m_CProps);
            m_TestInspector.BindObject(*xproperty::getObjectByType<cp_test>(), &m_CProps.m_Test);
            m_IKInspector.BindObject(*xproperty::getObjectByType<ik_props>(), &m_IK);
            m_OnIKBone = [this](xproperty::inspector& I, const xproperty::type::object& O, void* pInstance, std::string_view Path, const xproperty::any& V, bool& bHandled)
            {
                const bool bBone = Path.ends_with("BodyBone") || (Path.find("Limbs") != std::string_view::npos && (Path.ends_with("/Start") || Path.ends_with("/End")));
                if (bBone) xeditor::bone_field::DrawFrom(m_IKBones, I, O, pInstance, Path, V, bHandled);      // (no bones yet: the plain field stays)
            };
            m_IKInspector.m_Inspector.m_OnCustomRenderReplaceValue.Register(m_OnIKBone);
            m_SetupInspector.BindObject(*xproperty::getObjectByType<template_panel>(), &m_TemplateUI);
            m_SetupInspector.m_Inspector.m_OnChangeEvent.m_Delegates.clear();
            m_SetupInspector.m_Inspector.m_OnChangeEvent.Register<&session::OnTemplateChange>(*this);
            m_bLastNormalize = m_Settings.m_bNormalizeSize;

            AddPanel("Skeleton View",      dock::left,   [this] { RenderSkeletonView(); });
            if (pDevice) m_CameraToolbar.Init(m_Document.m_Guid.m_Instance.m_Value, 390.0f, 270.0f);      // with the gizmo's tools
            AddPanel("Skeleton Viewport",  dock::center, [this] { RenderViewport(); }, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            AddPanel("Bone Hierarchy",     dock::right,  [this] { RenderHierarchy(); });
            AddPanel("Description",        dock::right,  [this] { m_DescriptorInspector.Show(); });
            AddPanel("Joint Limits",       dock::right,  [this] { RenderConstraintsPanel(); });      // (was "Constraints": Tomas 2026-11-30 - engines use the word for runtime aim/parent constraints)
            AddPanel("IK",                 dock::right,  [this] { RenderIKPanel(); });

            m_bReady = pDevice && m_Scene.Init(*pDevice);
            Reload();
        }

        ~session() noexcept override
        {
            xresource::g_Mgr.ReleaseRef(m_Ref);
            m_Scene.Release();
        }

        bool m_bReady = false;

        desc*                     Desc() noexcept { return m_Document.isLoaded() ? static_cast<desc*>(m_Document.m_pDescriptor.get()) : nullptr; }
        xskeleton::skeleton*      Skeleton() noexcept { return m_Ref.empty() ? nullptr : xresource::g_Mgr.getResource(m_Ref); }

        void OnCompileStarted() noexcept override { xresource::g_Mgr.ReleaseRef(m_Ref); m_Ref.clear(); }
        void OnCompiled()       noexcept override { Reload(); }
        void OnDescriptorReplaced() noexcept override { RebuildNames(); }

        //----------------------------------------------------------------------------------------
        // Loading
        //----------------------------------------------------------------------------------------

        // The names the compiler saw, and the descriptor's own: hashed the way the compiler hashes a bone's name
        void RebuildNames() noexcept
        {
            m_Names.clear();
            m_RawNames.clear();
            auto Add = [&](std::string_view Raw)
            {
                const std::string Display = StripVBoneTag(Raw);
                const auto Hash = xstrtool::CRC32(Display);
                m_Names[Hash]    = Display;
                m_RawNames[Hash] = std::string(Raw);
            };
            for (auto& Name : m_Details.m_BoneList) Add(Name);
            Add("RuntimeRoot");     // xraw3d::anim::synthetic_root_name_v: made by the compiler, not a source node (skeleton_runtime_folding_plan.md)
            if (auto* pDesc = Desc())
            {
                std::function<void(const xskeleton_desc::bone&)> Walk = [&](const xskeleton_desc::bone& Node) { Add(Node.m_Name); for (auto& Child : Node.m_Bones) Walk(Child); };
                Walk(pDesc->m_RootBone);
            }
        }

        // The compiled skeleton, the names, the poses and what frames the view. In memory only: the descriptor gets an entry for every imported
        // bone so the whole hierarchy is editable, but saving is what writes it.
        void Reload() noexcept
        {
            xresource::g_Mgr.ReleaseRef(m_Ref);
            m_Ref.clear();
            m_ErrorMessage.clear();
            m_Selected.clear();
            m_iAnchor = m_iHovered = -1;
            m_JointKey.clear(); m_bTestPose = m_bPulling = false;

            auto* pDesc = Desc();
            if (!pDesc) { m_ErrorMessage = "The descriptor could not be read."; return; }

            m_Details = {};
            xtextfile::stream File;
            if (!File.Open(true, m_Document.m_LogPath + L"\\Details.txt", {}))
            {
                xproperty::settings::context Context;
                if (xproperty::sprop::serializer::Stream(File, m_Details, Context)
                 || (m_Details.m_bCompactTree && m_Details.StreamCompactTree(File, m_Details.m_RootBone))) m_Details = {};
            }
            // (the tree's one entry per bone is for browsing: the compiler matches overrides by name. Filling it in, or taking out an entry that set
            // nothing, is no change of the person's: opening a skeleton made it "changed" at every open, and Save said "ok" for nothing, 2026-12-31 - the
            // test skeleton held three empty entries of an earlier import. Only an override taken away, its bone gone from the import, is one to save)
            if (!pDesc->MergeWithDetails(m_Details).empty()) m_Document.m_bDirty = true;
            RebuildNames();

            if (!std::filesystem::exists(m_Document.m_ResourcePath)) { m_ErrorMessage = "Not compiled yet: compile the skeleton to see it."; return; }
            m_Ref.m_Instance = m_Document.m_Guid.m_Instance;
            auto* pSkeleton = xresource::g_Mgr.getResource(m_Ref);
            if (!pSkeleton) { m_Ref.clear(); m_ErrorMessage = "The compiled skeleton could not be loaded."; return; }
            m_Compiled     = xeditor::transform_gizmo::PreOf(pDesc->m_PreTransform);
            m_CompiledPost = xeditor::transform_gizmo::PreOf(pDesc->m_PostTransform);

            ComputePoses(*pSkeleton);
            const auto Bones = pSkeleton->getBones();
            m_IsTwist.assign(Bones.size(), false);
            for (int i = 0; i < int(Bones.size()); ++i)
                if (auto It = m_Names.find(pSkeleton->getBoneNames()[i].m_NameHash); It != m_Names.end()) m_IsTwist[i] = xstrtool::findI(It->second, "Twist") != std::string::npos;
        }

        // FROZEN: forward kinematics of the rest pose. BIND: the pose the mesh was skinned in, where the compiler saw skinning; a bone with none
        // hangs off its parent by its rest offset, or it would jump to an unrelated placement.
        void ComputePoses(const xskeleton::skeleton& Skeleton) noexcept
        {
            const auto Bones = Skeleton.getBones();
            const auto Rests = Skeleton.getBoneRests();
            m_WorldFrozen.resize(Bones.size());
            m_WorldBind.resize(Bones.size());
            std::vector<xmath::fmat4> Mats(Bones.size());

            xmath::fvec3 Center(0.0f, 0.0f, 0.0f);
            for (std::size_t i = 0; i < Bones.size(); ++i)
            {
                const xmath::fmat4 Local = Rests[i].m_RestPose.toMatrix();
                Mats[i] = Bones[i].m_iParent < 0 ? Local : Mats[Bones[i].m_iParent] * Local;
                auto& W = m_WorldFrozen[i];
                W.m_Position = Mats[i].ExtractPosition(); W.m_Right = Mats[i].Right(); W.m_Up = Mats[i].Up();
                Center += W.m_Position;
            }
            // The bind pose. A bone a mesh is bound to is where its bind puts it. One with no bind of its own (a CC rig's upper arm or forearm, moved
            // only through its twist bones) is placed from its nearest bound descendant, keeping their offset from the frozen pose: that offset
            // is the same in both poses (a twist bone only rolls, the wrist sits at the end of the forearm), while its own local rotation is not
            // (the arm hangs in one pose and is out in the other - composing it under the parent's bind put the elbow under the shoulder).
            // A bone with no bound descendant either follows its parent's bind with its frozen local transform.
            {
                std::vector<xmath::fmat4> Frozen = Mats;                            // the frozen world matrices from the loop above
                std::vector<int>          iBound(Bones.size(), -1);                 // nearest bound descendant (or itself)
                for (int i = static_cast<int>(Bones.size()) - 1; i >= 0; --i)     // children come after their parents: walk up
                {
                    if (!Bones[i].m_InvBindPose.isIdentity()) iBound[i] = i;
                    if (const int p = Bones[i].m_iParent; p >= 0 && iBound[p] != p && iBound[i] >= 0 && (iBound[p] < 0 || iBound[i] < iBound[p])) iBound[p] = iBound[i];
                }
                for (std::size_t i = 0; i < Bones.size(); ++i)
                {
                    auto& W = m_WorldBind[i];
                    W.m_bRealBindData = !Bones[i].m_InvBindPose.isIdentity();
                    if (W.m_bRealBindData)          Mats[i] = Bones[i].m_InvBindPose.Inverse();
                    else if (const int d = iBound[i]; d >= 0)
                                                    Mats[i] = Bones[d].m_InvBindPose.Inverse() * Frozen[d].Inverse() * Frozen[i];
                    else
                    {
                        const xmath::fmat4 Local = Rests[i].m_RestPose.toMatrix();
                        Mats[i] = Bones[i].m_iParent < 0 ? Local : Mats[Bones[i].m_iParent] * Local;
                    }
                    W.m_Position = Mats[i].ExtractPosition(); W.m_Right = Mats[i].Right(); W.m_Up = Mats[i].Up();
                }
            }

            // the character's forward (feet -> toes at rest, the measure the joint presets use; +Z when the feet do not say) in each bone's
            // frame: the motion glyph turns it with the bone (bone_world::m_FacingLocal)
            {
                std::vector<std::string> Nm; std::vector<std::int32_t> Pa; xanimation::pose Rp; float Fd = 0;
                m_Setup = {}; m_TemplateUI.m_bApplies = false;
                const auto Choice = Desc() ? Desc()->m_Template : xskeleton_desc::skeleton_template::AUTO;
                m_TemplateUI.m_Template = Choice;
                std::string Chosen; for (const auto& I : xskeleton_desc::skeleton_template_v) if (I.m_Value == std::uint32_t(Choice) && Choice != xskeleton_desc::skeleton_template::AUTO && Choice != xskeleton_desc::skeleton_template::NONE) Chosen = I.m_pName;
                if (JointRig(Nm, Pa, Rp) && Rp.count() == int(Bones.size()))
                {
                    std::vector<std::string_view> Vw(Nm.begin(), Nm.end());
                    Fd = xanimation::MeasureFacingDeg(xanimation::skeleton_view{ Pa }, Vw, Rp) * xskeleton_joints::deg_v;
                    const auto Ready = xanimation::ReadinessOf(xanimation::skeleton_view{ Pa }, Vw, Rp, Chosen);
                    m_Setup.m_Template = (Chosen.empty() ? "Auto: " : "") + Ready.m_Family.m_Family;
                    m_TemplateUI.m_bApplies = Choice != xskeleton_desc::skeleton_template::NONE && (!Chosen.empty() || Ready.m_Family.m_Family != "Generic") && !Ready.m_bNoMatch;     // (R186: a template whose names do not match does nothing)
                    for (const auto& W : Ready.m_Family.m_Why) m_Setup.m_Evidence += (m_Setup.m_Evidence.empty() ? "" : "; ") + W;
                    for (const auto& L : Ready.m_Lines)
                    {
                        if (L.starts_with("Body")) m_Setup.m_Body = L; else if (L.starts_with("Finger")) m_Setup.m_Fingers = L; else if (L.starts_with("Mirror")) m_Setup.m_Mirror = L;
                        else if (L.starts_with("Root motion")) m_Setup.m_RootMotion = L; else m_Setup.m_Review += (m_Setup.m_Review.empty() ? "" : "; ") + L;
                    }
                    if (m_Setup.m_Review.empty()) m_Setup.m_Review = "nothing to review";
                }
                const xmath::fvec3 Fw(std::sin(Fd), 0, std::cos(Fd));
                for (std::size_t i = 0; i < Bones.size(); ++i)
                {
                    const auto R = m_WorldFrozen[i].m_Right.NormalizeSafeCopy(), U = m_WorldFrozen[i].m_Up.NormalizeSafeCopy(), Z = R.Cross(U).NormalizeSafeCopy();
                    m_WorldFrozen[i].m_FacingLocal = m_WorldBind[i].m_FacingLocal = xmath::fvec3(Fw.Dot(R), Fw.Dot(U), Fw.Dot(Z));
                }
            }
            if (!Bones.empty()) Center /= float(Bones.size());
            float Radius = 0.5f;
            for (auto& W : m_WorldFrozen) Radius = std::max(Radius, (W.m_Position - Center).Length());
            for (auto& W : m_WorldBind)   Radius = std::max(Radius, (W.m_Position - Center).Length());
            m_Center = Center;
            m_Radius = Radius;
            m_Scene.m_bReframe = true;
        }

        //----------------------------------------------------------------------------------------
        // Names and selection
        //----------------------------------------------------------------------------------------

        float ViewScale() const noexcept { return m_Settings.m_bNormalizeSize && m_Radius > 1.0e-6f ? 1.0f / m_Radius : 1.0f; }

        std::string DisplayName(const xskeleton::skeleton& Skeleton, int iBone) const noexcept
        {
            const auto Hash = Skeleton.getBoneNames()[iBone].m_NameHash;
            if (auto It = m_Names.find(Hash); It != m_Names.end()) return It->second;
            return std::format("0x{:08X}", Hash);
        }

        // What the compiler matches overrides against: the name as imported, with its "vbone_" tag
        std::string RawName(const xskeleton::skeleton& Skeleton, int iBone) const noexcept
        {
            if (auto It = m_RawNames.find(Skeleton.getBoneNames()[iBone].m_NameHash); It != m_RawNames.end()) return It->second;
            return DisplayName(Skeleton, iBone);
        }

        std::string EffectiveName(const xskeleton::skeleton& Skeleton, int iBone) noexcept
        {
            if (auto* pDesc = Desc())
                if (const auto* pOverride = FindBoneOverride(pDesc->m_RootBone, RawName(Skeleton, iBone)); pOverride && !pOverride->m_Rename.empty()) return pOverride->m_Rename;
            return DisplayName(Skeleton, iBone);
        }

        // A plain click replaces the selection; Ctrl toggles one bone; Shift selects the bones between the anchor and this one, by index
        // (bones are stored parent before child, so the index tracks the hierarchy closely enough to be a sensible range)
        void Select(int iBone, bool bCtrl, bool bShift) noexcept
        {
            if (bShift && m_iAnchor != -1)
            {
                if (!bCtrl) m_Selected.clear();
                for (int i = std::min(m_iAnchor, iBone); i <= std::max(m_iAnchor, iBone); ++i) m_Selected.insert(i);
            }
            else if (bCtrl)
            {
                if (!m_Selected.erase(iBone)) m_Selected.insert(iBone);
                m_iAnchor = iBone;
            }
            else
            {
                m_Selected = { iBone };
                m_iAnchor  = iBone;
            }
        }

        void ClearSelectionUnlessModifier(bool bCtrl, bool bShift) noexcept
        {
            if (bCtrl || bShift) return;
            m_Selected.clear();
            m_iAnchor = -1;
        }

        // The bones an edit of this one applies to: the whole selection when it is part of a multi-bone selection, this one otherwise
        std::string EditTargets(const xskeleton::skeleton& Skeleton, int iBone, const std::string& Raw) const noexcept
        {
            std::string Text;
            if (iBone != -1 && m_Selected.count(iBone) && m_Selected.size() > 1) { for (int i : m_Selected) Text += RawName(Skeleton, i) + "\n"; }
            else Text = Raw;
            return xeditor::Quote(Text);
        }

        //----------------------------------------------------------------------------------------
        // Joint limits
        //----------------------------------------------------------------------------------------

        // the compiled skeleton as the joint resolution needs it: compiled names, parents, rest
        bool JointRig(std::vector<std::string>& Names, std::vector<std::int32_t>& Parents, xanimation::pose& Rest) noexcept
        {
            auto* pSkeleton = Skeleton();
            if (!pSkeleton) return false;
            const auto Bones = pSkeleton->getBones(); const auto Rests = pSkeleton->getBoneRests();
            const int N = int(Bones.size());
            Names.resize(N); Parents.resize(N); Rest.resize(N);
            for (int i = 0; i < N; ++i)
            {
                Names[i] = EffectiveName(*pSkeleton, i); Parents[i] = Bones[i].m_iParent;
                Rest.m_Position[i] = Rests[i].m_RestPose.m_Position; Rest.m_Rotation[i] = Rests[i].m_RestPose.m_Rotation.NormalizeSafeCopy(); Rest.m_Scale[i] = Rests[i].m_RestPose.m_Scale;
            }
            return true;
        }

        // the Template dropdown changed: the choice goes to the descriptor through SetTemplate (undoable), the setup is read again
        void OnTemplateChange(xproperty::inspector&, const xproperty::ui::undo::cmd&) noexcept
        {
            for (const auto& I : xskeleton_desc::skeleton_template_v) if (I.m_Value == std::uint32_t(m_TemplateUI.m_Template)) m_Undo.Execute(std::format("SetTemplate -Template \"{}\"", I.m_pName));
            m_bTemplateStale = true;
        }

        std::string DescriptorSnapshot() noexcept
        {
            xproperty::settings::context C;
            return xproperty::ui::undo::SnapshotToString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), C);
        }
        void ApplyDescriptorSnapshot(const std::string& S) noexcept
        {
            xproperty::settings::context C;
            xproperty::ui::undo::ApplySnapshotFromString(*m_Document.m_pDescriptor->getProperties(), m_Document.m_pDescriptor.get(), S, C);
        }

        // An edit of the joint overrides as ONE undo step: Edit changes the descriptor (or returns an error, and nothing changes); an edit
        // that changes nothing leaves no undo entry. Review states follow the rule: a reviewed joint whose geometry changed needs review.
        std::string CommitJointEdit(const std::string& Label, const std::function<std::string(desc&)>& Edit) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return "nothing loaded";
            const auto Before = xskeleton_joints::JointState(*pDesc);
            if (auto Err = Edit(*pDesc); !Err.empty()) { xskeleton_joints::ApplyJointState(*pDesc, Before); return Err; }
            for (auto& O : pDesc->m_JointOverrides)
                if (O.m_Review != xskeleton_desc::joint_review::PENDING && !O.m_ReviewedHash.empty())
                    O.m_Review = xskeleton_joints::ReviewHash(O) == O.m_ReviewedHash ? xskeleton_desc::joint_review::REVIEWED : xskeleton_desc::joint_review::NEEDS_REVIEW;
            const auto After = xskeleton_joints::JointState(*pDesc);
            if (After == Before) { xskeleton_joints::ApplyJointState(*pDesc, Before); return "no change"; }      // (an edit the state does not carry is put back, never left half-done)
            xskeleton_joints::ApplyJointState(*pDesc, Before);
            if (auto Err = m_Undo.Execute(std::format("JointEdit -Label {} -Before {} -After {}", xeditor::Quote(Label), xeditor::Quote(Before), xeditor::Quote(After))); !Err.empty()) return Err;
            m_Document.m_bDirty = true;
            return {};
        }

        static std::vector<float> Floats(const std::string& S)
        {
            std::vector<float> V; std::size_t i = 0;
            while (i < S.size())
            {
                while (i < S.size() && (S[i] == ' ' || S[i] == ',')) ++i;
                if (i >= S.size()) break;
                float f = 0; auto R = std::from_chars(S.data() + i, S.data() + S.size(), f);
                if (R.ec != std::errc{}) return {};
                V.push_back(f); i = std::size_t(R.ptr - S.data());
            }
            return V;
        }
        static bool AxisWord(std::string_view W, xskeleton_desc::joint_axis& A)
        {
            if (xstrtool::findI(W, "free") == 0) { A = xskeleton_desc::joint_axis::FREE; return true; }
            if (xstrtool::findI(W, "lim") == 0)  { A = xskeleton_desc::joint_axis::LIMITED; return true; }
            if (xstrtool::findI(W, "lock") == 0) { A = xskeleton_desc::joint_axis::LOCKED; return true; }
            return false;
        }

        // the mirrored override of Src's limit for bone Dst (frame aware); empty when there is no mirror bone
        std::string MirrorInto(desc& D, const xskeleton_joints::resolution& R, std::span<const std::string> Names, std::span<const std::int32_t> Parents, const xanimation::pose& Rest
                              , int Src, bool bForce, std::string& Note)
        {
            std::vector<std::string_view> Views(Names.begin(), Names.end());
            const int Dst = xanimation::FindMirrorBone(Views, Src);
            if (Dst < 0 || Dst == Src) return std::format("'{}' has no bone on the other side (a centre bone, or an unknown name pattern)", Names[Src]);
            const int N = int(Names.size());
            std::vector<xmath::fquat> W(N);
            for (int i = 0; i < N; ++i) W[i] = Parents[i] < 0 ? Rest.m_Rotation[i] : W[Parents[i]] * Rest.m_Rotation[i];
            const float Fd = xanimation::MeasureFacingDeg(xanimation::skeleton_view{ Parents }, Views, Rest) * xskeleton_joints::deg_v;
            const xmath::fvec3 Lateral(std::cos(Fd), 0, -std::sin(Fd));
            xanimation::frame_confidence C;
            const auto DstFrame = R.m_Limits[Dst].m_Type != xanimation::joint_type::FREE ? R.m_Limits[Dst].m_Frame : xanimation::SuggestFrame(Parents, Rest, Dst, C);
            const auto DstLong = W[Dst] * (DstFrame * xmath::fvec3(1, 0, 0));
            float Asym = 0;
            const auto M = xanimation::Mirror(R.m_Limits[Src], W[Src], W[Dst], Rest.m_Rotation[Dst], Lateral, &DstLong, &Asym);
            xskeleton_desc::joint_override O;
            if (const auto* pOld = D.findJointOverride(Names[Dst])) O = *pOld;
            O.m_BoneName = Names[Dst];
            const bool bSameFrame = std::abs(xmath::fquat::Dot(M.m_Frame, DstFrame)) > std::cos(0.25f * xskeleton_joints::deg_v);
            xskeleton_joints::SetOverrideFields(O, M, !bSameFrame);
            if (const auto* pOld = D.findJointOverride(Names[Dst]); pOld && pOld->m_Review == xskeleton_desc::joint_review::REVIEWED && !bForce
                && xskeleton_joints::ReviewHash(O) != pOld->m_ReviewedHash)
                return std::format("'{}' is reviewed and differs from the mirror of '{}' (an asymmetric pair): -Force 1 overwrites it", Names[Dst], Names[Src]);
            if (const auto* pSrcO = D.findJointOverride(Names[Src])) O.m_Source = pSrcO->m_Source;
            O.m_Provenance = std::format("mirrored from {}", Names[Src]);
            if (auto* pOld = D.findJointOverride(Names[Dst])) *pOld = O; else D.m_JointOverrides.push_back(O);
            if (Asym > 5.0f * xskeleton_joints::deg_v) Note += std::format(" (the rest poses differ by {:.1f} degrees: check '{}')", Asym / xskeleton_joints::deg_v, Names[Dst]);
            return {};
        }

        static const char* JointCmdName(joint_cmd::kind K) noexcept
        {
            switch (K) { case joint_cmd::kind::info: return "JointsInfo"; case joint_cmd::kind::set: return "JointSet"; case joint_cmd::kind::reset: return "JointReset";
                         case joint_cmd::kind::mirror: return "JointMirror"; case joint_cmd::kind::review: return "JointReview"; case joint_cmd::kind::view: return "JointsView";
                         case joint_cmd::kind::analyze: return "JointAnalyze"; case joint_cmd::kind::apply: return "JointApplyProposal"; default: return "JointLimits"; }
        }

        std::string RunJoint(joint_cmd& Cmd) noexcept
        {
            using namespace xeditor::cmd_util;
            auto* pDesc = Desc();
            if (!pDesc) return std::format("{}: nothing loaded", JointCmdName(Cmd.m_Kind));
            std::vector<std::string> Names; std::vector<std::int32_t> Parents; xanimation::pose Rest;
            if (Cmd.m_Kind == joint_cmd::kind::view)
            {
                std::string On, Reset; GetArg(Cmd.m_Parser, Cmd.m_hA, On); GetArg(Cmd.m_Parser, Cmd.m_hB, Reset);
                if (!On.empty()) { m_bJointsMode = On == "1" || On == "true"; if (m_bJointsMode) EnterJoints(); else LeaveJoints(); }
                if (Reset == "1" || Reset == "true") { m_PullTwist = 0; m_bPullRot = false; m_bSwivel = false; m_bTestPose = m_bPullHeld = m_bPullResolve = false; m_PullNote.clear(); m_AtLimit.clear(); }     // (as the panel's Reset pose)
                const int b = SelectedJoint();
                std::string Filter, Inc, Fr, FrA, Chk, Asym, Said;
                GetArg(Cmd.m_Parser, Cmd.m_hC, Filter); GetArg(Cmd.m_Parser, Cmd.m_hD, Inc); GetArg(Cmd.m_Parser, Cmd.m_hE, Fr); GetArg(Cmd.m_Parser, Cmd.m_hF, FrA); GetArg(Cmd.m_Parser, Cmd.m_hG, Chk); GetArg(Cmd.m_Parser, Cmd.m_hMirror, Asym);
                UpdateJoints();
                std::vector<std::string_view> Vw(m_JNames.begin(), m_JNames.end());
                const int Oth = b >= 0 && b < int(m_JNames.size()) ? xanimation::FindMirrorBone(Vw, b) : -1;
                const bool bSymV = m_bJointSymmetry && Oth >= 0 && Oth != b;
                if (!Filter.empty()) m_JFilter = xstrtool::findI(Filter, "chain") == 0 ? joint_filter::CHAIN : xstrtool::findI(Filter, "att") == 0 ? joint_filter::ATTENTION : xstrtool::findI(Filter, "all") == 0 ? joint_filter::ALL : joint_filter::SELECTED;
                if (!Inc.empty() && b >= 0)
                {
                    if (Inc == "1") { m_bJInclude = true; m_bJIncludeBall = false; m_JIncludeBone = b; m_bTestPose = false; m_PullNote.clear(); }
                    else if (xstrtool::findI(Inc, "ball") == 0) m_bJIncludeBall = true;
                    else if (xstrtool::findI(Inc, "acc") == 0) Said = IncludeAccept(bSymV);
                    else { m_bJInclude = m_bJIncludeBall = false; m_bTestPose = false; m_PullNote.clear(); m_JointKey.clear(); }
                }
                if (!Fr.empty() && b >= 0 && b < int(m_JNames.size()))
                {
                    const auto& Lb = m_JointRes.m_Limits[b];
                    if (xstrtool::findI(Fr, "conf") == 0) Said = JointCommand(std::format("JointSet -Bone {} -Frame \"{} {} {} {}\"{}", xeditor::Quote(m_JNames[b]), Lb.m_Frame.m_X, Lb.m_Frame.m_Y, Lb.m_Frame.m_Z, Lb.m_Frame.m_W, bSymV ? " -Mirror 1" : ""));
                    else if (xstrtool::findI(Fr, "clip") == 0) { xmath::fquat Fq; if (FrameFromClips(b, Fq)) { m_bJFramePending = true; m_JFrameBone = b; m_JFrameNew = Fq; Said = "frame pending (snapped to the clips' bend axis)"; } else Said = "snap to clips: no package evidence moves this joint"; }
                    else if (xstrtool::findI(Fr, "snap") == 0) { xmath::fquat Fq; if (FrameFromPoseBend(b, Fq)) { m_bJFramePending = true; m_JFrameBone = b; m_JFrameNew = Fq; Said = "frame pending (snapped to the pose's bend)"; } else Said = "snap: the joint is not bent in the test pose"; }
                    else { char* pEnd = nullptr; const float Roll = std::strtof(Fr.c_str(), &pEnd); m_bJFramePending = true; m_JFrameBone = b; m_JFrameRoll = Roll; m_JFrameNew = (Lb.m_Frame * xanimation::details::AxisAngle(xanimation::details::AxX, Roll * xskeleton_joints::deg_v)).NormalizeCopy(); Said = "frame pending (rolled)"; }
                }
                if (!FrA.empty()) { if (xstrtool::findI(FrA, "rot") == 0) Said = ApplyFrame(false, bSymV); else if (xstrtool::findI(FrA, "keep") == 0) Said = ApplyFrame(true, bSymV); else { m_bJFramePending = false; m_JFrameRoll = 0; } }
                if (Chk == "1" && b >= 0) { m_JCheckT = 0; m_JCheckBone = b; }
                {   // the console's drag (Pull) and the skin's alignment (SkinCheck): what the mouse does, measurable (Tomas 2026-11-28)
                    std::string Pull, SkinC, Plant; GetArg(Cmd.m_Parser, Cmd.m_hPull, Pull); GetArg(Cmd.m_Parser, Cmd.m_hSkinCheck, SkinC); GetArg(Cmd.m_Parser, Cmd.m_hH, Plant);
                    if (!Plant.empty()) Said = SetPlantFeet(Plant == "1");
                    if (!Pull.empty())
                    {
                        float d[3] = {};
                        if (b < 0 || std::sscanf(Pull.c_str(), "%f %f %f", &d[0], &d[1], &d[2]) != 3) Said = "Pull: select a joint and give \"dx dy dz\"";
                        else if ((m_PullEff = FirstChild(b)) < 0 || m_PullEff >= int(m_FrozenView.size())) Said = "Pull: the selected joint has no child to pull (or the view has not drawn yet)";
                        else
                        {
                            const float S = ViewScale();
                            m_PullBone = b; m_Ik.Setup(m_JParents, m_JointRes.m_Limits);
                            m_PullPlane = m_PullTargetView = BeginPullBase(S) + xmath::fvec3(d[0], d[1], d[2]) * S;      // (from the hand where the pull starts)
                            SolvePull(S); m_bPullHeld = true;
                            Said = m_PullNote; for (const auto& [j, F] : m_AtLimit) Said += std::format("; {} {}", m_JNames[std::size_t(j)], F);
                        }
                    }
                    {
                        std::string Sc, Dc, Rc, Lc; GetArg(Cmd.m_Parser, Cmd.m_hSaveCheck, Sc); GetArg(Cmd.m_Parser, Cmd.m_hDeleteCheck, Dc); GetArg(Cmd.m_Parser, Cmd.m_hRunChecks, Rc); GetArg(Cmd.m_Parser, Cmd.m_hLoadCheck, Lc);
                        if (!Sc.empty()) Said = SaveCheck(Sc);
                        if (!Dc.empty()) Said = DeleteCheck(Dc);
                        if (!Lc.empty()) { Said = "LoadCheck: no test pose named " + Lc; if (pDesc) for (const auto& C : pDesc->m_PoseChecks) if (C.m_Name == Lc) Said = ApplyCheck(C) ? m_PullNote : "LoadCheck: its bones are gone"; }
                        if (Rc == "1")
                        {
                            RunChecks(); int nPass = 0; for (const auto& Rz : m_CheckRes) nPass += Rz.m_bPass;
                            Said = std::format("{} of {} test poses pass", nPass, m_CheckRes.size());
                            if (pDesc) for (std::size_t i = 0; i < m_CheckRes.size() && i < pDesc->m_PoseChecks.size(); ++i) Said += std::format("; {} {} ({} pose(s) run): {}", m_CheckRes[i].m_bPass ? "PASS" : "FAIL", pDesc->m_PoseChecks[i].m_Name, m_CheckRes[i].m_Poses.size(), m_CheckRes[i].m_Note);
                        }
                    }
                    { std::string Ax; GetArg(Cmd.m_Parser, Cmd.m_hPullAxis, Ax); if (!Ax.empty()) { m_PullAxis = (Ax == "X" || Ax == "x") ? 1 : (Ax == "Y" || Ax == "y") ? 2 : (Ax == "Z" || Ax == "z") ? 3 : 0; Said = std::format("the pull moves {}", m_PullAxis ? std::string("along ") + "XYZ"[m_PullAxis - 1] : std::string("freely")); } }
                    std::string Pn, Upn; GetArg(Cmd.m_Parser, Cmd.m_hPin, Pn); GetArg(Cmd.m_Parser, Cmd.m_hUnpin, Upn);
                    auto BoneOf = [&](const std::string& Nm) { for (int i = 0; i < int(m_JNames.size()); ++i) if (m_JNames[std::size_t(i)] == Nm) return i; return -1; };
                    if (!Pn.empty())
                    {
                        std::string Nm = Pn, Md; if (const auto sp = Pn.find(' '); sp != std::string::npos) { Nm = Pn.substr(0, sp); Md = Pn.substr(sp + 1); }
                        const int Mode = Md.empty() || xstrtool::findI(Md, "both") == 0 ? 3 : xstrtool::findI(Md, "pos") == 0 ? 1 : xstrtool::findI(Md, "rot") == 0 ? 2 : 3;
                        const int pb = BoneOf(Nm);
                        Said = pb < 0 ? "Pin: no bone named " + Nm : PinBone(pb, Mode);
                        if (pb >= 0 && m_bPullHeld) { SolvePull(ViewScale()); Said += "; " + m_PullNote; }
                    }
                    if (!Upn.empty()) { Said = UnpinBone(xstrtool::findI(Upn, "all") == 0 ? -1 : BoneOf(Upn)); if (m_bPullHeld) SolvePull(ViewScale()); }
                    std::string Sw; GetArg(Cmd.m_Parser, Cmd.m_hSwivel, Sw);
                    if (!Sw.empty())
                    {
                        float d[3] = {};
                        const int n = std::sscanf(Sw.c_str(), "%f %f %f", &d[0], &d[1], &d[2]);
                        if (b < 0 || (!m_bPullHeld && ((m_PullEff = FirstChild(b)) < 0 || m_PullEff >= int(m_FrozenView.size())))) Said = "Swivel: select a joint with a child (and let the view draw)";
                        else if (n == 1 && d[0] == 0) { m_bSwivel = false; if (m_bPullHeld) SolvePull(ViewScale()); Said = "no swivel; " + m_PullNote; }
                        else if (n != 3) Said = "Swivel: \"dx dy dz\" metres, or 0";
                        else
                        {
                            const float S = ViewScale();
                            if (!m_bPullHeld) { m_PullBone = b; m_Ik.Setup(m_JParents, m_JointRes.m_Limits); m_PullPlane = m_PullTargetView = BeginPullBase(S); }
                            std::vector<xmath::fquat> Rr; std::vector<xmath::fvec3> P0, P1;      // (from the joint where the pull started)
                            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_JRest, Rr, P0);
                            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_PullBase, Rr, P1);
                            m_SwivelTargetView = m_FrozenView[m_PullBone] + (P1[m_PullBone] - P0[m_PullBone]) * S + xmath::fvec3(d[0], d[1], d[2]) * S;
                            m_bSwivel = true; SolvePull(S); m_bPullHeld = true;
                            Said = m_PullNote; for (const auto& [j, F] : m_AtLimit) Said += std::format("; {} {}", m_JNames[std::size_t(j)], F);
                        }
                    }
                    std::string Tw; GetArg(Cmd.m_Parser, Cmd.m_hI, Tw);
                    if (!Tw.empty())
                    {
                        if (b < 0 || (!m_bPullHeld && ((m_PullEff = FirstChild(b)) < 0 || m_PullEff >= int(m_FrozenView.size())))) Said = "PullTwist: select a joint with a child (and let the view draw)";
                        else
                        {
                            const float S = ViewScale();
                            if (!m_bPullHeld) { m_PullBone = b; m_Ik.Setup(m_JParents, m_JointRes.m_Limits); m_PullPlane = m_PullTargetView = BeginPullBase(S); }
                            m_PullTwist = std::clamp(std::strtof(Tw.c_str(), nullptr), -175.0f, 175.0f) * 0.017453293f;
                            SolvePull(S); m_bPullHeld = true;
                            Said = m_PullNote; for (const auto& [j, F] : m_AtLimit) Said += std::format("; {} {}", m_JNames[std::size_t(j)], F);
                        }
                    }
                    std::string Ro; GetArg(Cmd.m_Parser, Cmd.m_hRotate, Ro);
                    if (!Ro.empty())
                    {
                        float d[3] = {};
                        const int n = std::sscanf(Ro.c_str(), "%f %f %f", &d[0], &d[1], &d[2]);
                        if (b < 0 || (!m_bPullHeld && ((m_PullEff = FirstChild(b)) < 0 || m_PullEff >= int(m_FrozenView.size())))) Said = "Rotate: select a joint with a child (and let the view draw)";
                        else if (n == 1 && d[0] == 0) { m_bPullRot = false; if (m_bPullHeld) SolvePull(ViewScale()); Said = "no rotation; " + m_PullNote; }
                        else if (n != 3) Said = "Rotate: \"rx ry rz\" degrees, or 0";
                        else
                        {
                            const float S = ViewScale();
                            if (!m_bPullHeld) { m_PullBone = b; m_Ik.Setup(m_JParents, m_JointRes.m_Limits); m_PullPlane = m_PullTargetView = BeginPullBase(S); }
                            const auto Q = xanimation::details::AxisAngle(xmath::fvec3(0, 0, 1), d[2] * 0.017453293f) * xanimation::details::AxisAngle(xmath::fvec3(0, 1, 0), d[1] * 0.017453293f) * xanimation::details::AxisAngle(xmath::fvec3(1, 0, 0), d[0] * 0.017453293f);
                            m_PullRot = (Q * PullEffRotation()).NormalizeCopy(); m_bPullRot = true; m_PullTwist = 0;
                            SolvePull(S); m_bPullHeld = true;
                            Said = m_PullNote; for (const auto& [j, F] : m_AtLimit) Said += std::format("; {} {}", m_JNames[std::size_t(j)], F);
                        }
                    }
                    if (SkinC == "1") Said = SkinCheck();
                    {   std::string Nx; GetArg(Cmd.m_Parser, Cmd.m_hNextCheck, Nx); if (Nx == "1") Said = NextCheck(); }
                    {   std::string Ap, Sp, Dp; GetArg(Cmd.m_Parser, Cmd.m_hAddPose, Ap); GetArg(Cmd.m_Parser, Cmd.m_hSavePose, Sp); GetArg(Cmd.m_Parser, Cmd.m_hDeletePose, Dp);
                        auto Split = [](const std::string& V, int& k) { const auto q = V.rfind('|'); k = q == std::string::npos ? 0 : std::atoi(V.c_str() + q + 1); return V.substr(0, q); };
                        int k = 0;
                        if (!Ap.empty()) Said = EditPose(Ap, 0, 0);
                        if (!Sp.empty()) { const auto N = Split(Sp, k); Said = EditPose(N, k, 1); }
                        if (!Dp.empty()) { const auto N = Split(Dp, k); Said = EditPose(N, k, 2); } }
                    {   std::string Mv; GetArg(Cmd.m_Parser, Cmd.m_hMoved, Mv);
                        if (Mv == "1") Said = MovedBones(); }
                }
                if (xstrtool::findI(Chk, "rev") == 0 && m_JCheckT == -2 && m_JCheckBone >= 0) { Said = JointCommand(std::format("JointReview -Bone {}{} -By User", xeditor::Quote(m_JNames[m_JCheckBone]), bSymV ? " -Mirror 1" : "")); m_JCheckT = -1; }
                if (!Asym.empty() && m_bJAsymPopup) Said = ResolveAsym(xstrtool::findI(Asym, "over") == 0 ? 0 : xstrtool::findI(Asym, "this") == 0 ? 1 : 2);
                std::string Hs;
                for (const auto& H : m_JHandles) Hs += std::format("{}{} {:.0f} {:.0f}", Hs.empty() ? "" : ", ", JHTag(H.m_Kind), H.m_Screen.x, H.m_Screen.y);
                for (const auto& [pb, H] : m_PinHeads) Hs += std::format("{}pin {} {:.0f} {:.0f}", Hs.empty() ? "" : ", ", m_JNames[std::size_t(pb)], H.x, H.y);      // (a pin's head: click it to remove the pin)
                static constexpr const char* FiltN[] = { "selected", "chain", "attention", "all" };
                return std::format("JointsView: {}; selected {}; handle {}; test pose {}; last pull: {}; handles: {}; filter {}; attention {}; include {}; frame pending {}; check {}; asym popup {}{}{}"
                    , m_bJointsMode ? "on" : "off", b >= 0 && b < int(m_JNames.size()) ? m_JNames[b] : "(none)"
                    , m_PullEff >= 0 ? std::format("{:.0f} {:.0f}", m_HandleScreen.x, m_HandleScreen.y) : "(none)", m_bTestPose ? "yes" : "no", m_PullNote.empty() ? "(none)" : m_PullNote
                    , Hs.empty() ? "(none)" : Hs, FiltN[int(m_JFilter)], JointAttention().size()
                    , !m_bJInclude ? std::string("off") : m_bJIncludeValid ? std::format("on (proposal {}; off-model {})", xskeleton_joints::Describe(m_JIncludeProposal), m_JIncludeRep.m_nOffModel) : std::string("on (no pose yet)")
                    , m_bJFramePending ? "yes" : "no", m_JCheckT == -1 ? std::string("off") : m_JCheckT == -2 ? std::string("asking") : std::format("{:.1f} s", m_JCheckT)
                    , m_bJAsymPopup ? "yes" : "no", Said.empty() ? "" : "; said: ", Said);
            }
            if (Cmd.m_Kind != joint_cmd::kind::mode && !JointRig(Names, Parents, Rest)) return std::format("{}: no compiled skeleton (compile it first)", JointCmdName(Cmd.m_Kind));
            if (Cmd.m_Kind == joint_cmd::kind::analyze)
            {
                std::string Pk, Inc, Worst; GetArg(Cmd.m_Parser, Cmd.m_hA, Pk); GetArg(Cmd.m_Parser, Cmd.m_hB, Inc); GetArg(Cmd.m_Parser, Cmd.m_hBone, Worst);
                if (!Worst.empty()) return "JointAnalyze: " + FitShowWorst(Worst);
                FitLoadSources();
                if (!Pk.empty()) for (auto& S : m_FitSources) S.m_bUse = xstrtool::findI(Pk, S.m_Package) != std::string::npos;
                m_bFitIncludeReviewed = Inc == "1" || Inc == "true";
                return "JointAnalyze: " + FitAnalyze();
            }
            if (Cmd.m_Kind == joint_cmd::kind::apply)
            {
                std::string Bs; GetArg(Cmd.m_Parser, Cmd.m_hA, Bs);
                if (!Bs.empty()) for (auto& Rw : m_FitRows) Rw.m_bSelected = Rw.m_Bone >= 0 && Rw.m_Bone < int(m_JNames.size()) && (" " + Bs + " ").find(" " + m_JNames[Rw.m_Bone] + " ") != std::string::npos;
                return "JointApplyProposal: " + FitApply();
            }
            auto R = xskeleton_joints::Resolve(*pDesc, Names, Parents, Rest);
            std::string BoneName; GetArg(Cmd.m_Parser, Cmd.m_hBone, BoneName);
            int iBone = -1;
            for (int i = 0; i < int(Names.size()); ++i) if (Names[i] == BoneName) iBone = i;
            if (!BoneName.empty() && iBone < 0) return std::format("{}: no bone '{}'", JointCmdName(Cmd.m_Kind), BoneName);
            std::string MirrorArg, ForceArg; GetArg(Cmd.m_Parser, Cmd.m_hMirror, MirrorArg); GetArg(Cmd.m_Parser, Cmd.m_hForce, ForceArg);
            const bool bMirror = MirrorArg == "1" || MirrorArg == "true", bForce = ForceArg == "1" || ForceArg == "true";

            switch (Cmd.m_Kind)
            {
            case joint_cmd::kind::info:
            {
                std::string T = std::format("Joint limits {} (profile {}): {} overrides, {} preset ({} frames need confirmation), {} unspecified\n"
                    , pDesc->m_JointLimits == xskeleton_desc::joint_limits_mode::ON ? "ON" : "OFF (a preview: compiled skeletons have no limits)"
                    , xskeleton_joints::ProfileName(R.m_Profile), R.m_nOverride, R.m_nPreset, R.m_nNeedFrame, R.m_nUnspecified);
                for (int i = 0; i < int(Names.size()); ++i)
                    if (iBone < 0 || i == iBone) T += std::format("{}: {} | {} | {}\n", i, Names[i], R.m_Source[i], xskeleton_joints::Describe(R.m_Limits[i]));
                for (const auto& Wn : R.m_Warnings) T += "warning: " + Wn + "\n";
                for (const auto& E : R.m_Errors) T += "error: " + E + "\n";
                return T;
            }
            case joint_cmd::kind::mode:
            {
                std::string Mode, Profile; GetArg(Cmd.m_Parser, Cmd.m_hA, Mode); GetArg(Cmd.m_Parser, Cmd.m_hB, Profile);
                if (!Profile.empty())
                {
                    xskeleton_desc::joint_profile P;
                    if (xstrtool::findI(Profile, "creature") != std::string::npos) P = xskeleton_desc::joint_profile::CREATURE_V1;
                    else if (xstrtool::findI(Profile, "v4") != std::string::npos) P = xskeleton_desc::joint_profile::HUMANOID_V4;
                    else if (xstrtool::findI(Profile, "v3") != std::string::npos) P = xskeleton_desc::joint_profile::HUMANOID_V3;
                    else if (xstrtool::findI(Profile, "v2") != std::string::npos) P = xskeleton_desc::joint_profile::HUMANOID_V2;
                    else if (xstrtool::findI(Profile, "v1") != std::string::npos) P = xskeleton_desc::joint_profile::HUMANOID_V1;
                    else if (xstrtool::findI(Profile, "none") == 0) P = xskeleton_desc::joint_profile::NONE;
                    else return "JointLimits: -Profile \"Humanoid v1\", \"Humanoid v2\", \"Humanoid v3\", \"Humanoid v4\", \"Creature v1\" or None";
                    if (!JointRig(Names, Parents, Rest)) return "JointLimits: no compiled skeleton (compile it first)";
                    // how many joints the change moves: the resolutions before and after, joint by joint
                    const auto Old = pDesc->m_JointProfile;
                    const auto A = xskeleton_joints::Resolve(*pDesc, Names, Parents, Rest);
                    pDesc->m_JointProfile = P; const auto B = xskeleton_joints::Resolve(*pDesc, Names, Parents, Rest); pDesc->m_JointProfile = Old;
                    int nChanged = 0;
                    for (std::size_t i = 0; i < A.m_Limits.size(); ++i) nChanged += xskeleton_joints::Describe(A.m_Limits[i]) != xskeleton_joints::Describe(B.m_Limits[i]);
                    const auto Err = CommitJointEdit(std::format("Joint profile {}", xskeleton_joints::ProfileName(P)), [&](desc& D) { D.m_JointProfile = P; return std::string{}; });
                    if (!Err.empty()) return "JointLimits: " + Err;
                    if (Mode.empty()) return std::format("JointLimits: profile {} ({} joints change)", xskeleton_joints::ProfileName(P), nChanged);
                }
                if (Mode.empty()) return "JointLimits: -Mode On|Off and/or -Profile name";
                const bool bOn = xstrtool::findI(Mode, "on") == 0;
                if (!bOn && xstrtool::findI(Mode, "off") != 0) return "JointLimits: -Mode On or Off";
                auto Newest = xskeleton_desc::joint_profile::HUMANOID_V4;
                if (bOn && pDesc->m_JointLimits != xskeleton_desc::joint_limits_mode::ON) { if (!JointRig(Names, Parents, Rest)) return "JointLimits: no compiled skeleton (compile it first)"; Newest = xskeleton_joints::Resolve(*pDesc, Names, Parents, Rest).m_Profile; }      // (off: the newest for this body)
                const auto Err = CommitJointEdit(bOn ? "Joint limits on" : "Joint limits off", [&](desc& D) { if (bOn && D.m_JointLimits != xskeleton_desc::joint_limits_mode::ON) D.m_JointProfile = Newest;      // pinned on activation
                                                                                                     D.m_JointLimits = bOn ? xskeleton_desc::joint_limits_mode::ON : xskeleton_desc::joint_limits_mode::OFF; return std::string{}; });
                return Err.empty() ? std::format("JointLimits: {} (compile to apply)", bOn ? "on" : "off") : "JointLimits: " + Err;
            }
            case joint_cmd::kind::set:
            {
                std::string Geo, Hinge, Swing, Twist, Axes, Frame, Source;
                GetArg(Cmd.m_Parser, Cmd.m_hA, Geo); GetArg(Cmd.m_Parser, Cmd.m_hB, Hinge); GetArg(Cmd.m_Parser, Cmd.m_hC, Swing); GetArg(Cmd.m_Parser, Cmd.m_hD, Twist);
                GetArg(Cmd.m_Parser, Cmd.m_hE, Axes); GetArg(Cmd.m_Parser, Cmd.m_hF, Frame); GetArg(Cmd.m_Parser, Cmd.m_hG, Source); std::string Relaxed, Tone; GetArg(Cmd.m_Parser, Cmd.m_hH, Relaxed); GetArg(Cmd.m_Parser, Cmd.m_hI, Tone);
                std::string Note;
                const auto Err = CommitJointEdit(std::format("Joint limit {}", BoneName), [&](desc& D) -> std::string
                {
                    xskeleton_desc::joint_override O;
                    if (const auto* pOld = D.findJointOverride(BoneName)) O = *pOld;
                    else { O.m_BoneName = BoneName; xskeleton_joints::SetOverrideFields(O, R.m_Limits[iBone], false); if (O.m_Geometry == xskeleton_desc::joint_geometry::FREE && Geo.empty()) O.m_Geometry = xskeleton_desc::joint_geometry::BALL;
                           if (R.m_Limits[iBone].m_Type == xanimation::joint_type::FREE) { O.m_SwingRadius = { 45, 45 }; O.m_TwistHalf = 45; } }
                    if (!Geo.empty())
                    {
                        if (xstrtool::findI(Geo, "free") == 0) O.m_Geometry = xskeleton_desc::joint_geometry::FREE;
                        else if (xstrtool::findI(Geo, "fixed") == 0) O.m_Geometry = xskeleton_desc::joint_geometry::FIXED;
                        else if (xstrtool::findI(Geo, "hinge") == 0) O.m_Geometry = xskeleton_desc::joint_geometry::HINGE;
                        else if (xstrtool::findI(Geo, "ball") == 0) O.m_Geometry = xskeleton_desc::joint_geometry::BALL;
                        else return std::format("-Geometry '{}': Free, Fixed, Hinge or Ball", Geo);
                    }
                    if (!Hinge.empty()) { auto V = Floats(Hinge); if (V.size() != 2) return "-Hinge: \"min max\""; O.m_HingeMin = V[0]; O.m_HingeMax = V[1]; }
                    if (!Swing.empty()) { auto V = Floats(Swing); if (V.size() != 4) return "-Swing: \"centre_y centre_z radius_y radius_z\""; O.m_SwingCentre = { V[0], V[1] }; O.m_SwingRadius = { V[2], V[3] }; }
                    if (!Twist.empty()) { auto V = Floats(Twist); if (V.size() != 2) return "-Twist: \"centre half\""; O.m_TwistCentre = V[0]; O.m_TwistHalf = V[1]; }
                    if (!Axes.empty())
                    {
                        std::vector<std::string> Words; { std::string W; for (char c : Axes + " ") { if (c == ' ' || c == ',') { if (!W.empty()) Words.push_back(W); W.clear(); } else W += c; } }
                        if (Words.size() != 3 || !AxisWord(Words[0], O.m_SwingY) || !AxisWord(Words[1], O.m_SwingZ) || !AxisWord(Words[2], O.m_Twist)) return "-Axes: \"swing_y swing_z twist\", each Free, Limited or Locked";
                    }
                    if (!Frame.empty())
                    {
                        if (xstrtool::findI(Frame, "sugg") == 0) O.m_bFrameSet = false;
                        else { auto V = Floats(Frame); if (V.size() != 4) return "-Frame: \"x y z w\" or Suggested"; O.m_bFrameSet = true; O.m_Frame = xmath::fquat(V[0], V[1], V[2], V[3]).NormalizeSafeCopy(); }
                    }
                    if (!Relaxed.empty()) { auto V = Floats(Relaxed); if (V.size() != 3) return "-Relaxed: \"swing_y swing_z twist\""; O.m_Relaxed = { V[0], V[1], V[2] }; }
                    if (!Tone.empty()) { auto V = Floats(Tone); if (V.size() != 1 || V[0] < 0) return "-Tone: one number >= 0"; O.m_Tone = V[0]; }
                    if (!Source.empty()) O.m_Source = xstrtool::findI(Source, "fit") == 0 ? xskeleton_desc::joint_source::FITTED : xstrtool::findI(Source, "pre") == 0 ? xskeleton_desc::joint_source::PRESET : xskeleton_desc::joint_source::CUSTOM;
                    // validated before it is accepted (atomic: a bad field changes nothing)
                    if (const char* pBad = xanimation::Validate(xskeleton_joints::LimitFromOverride(O, Rest.m_Rotation[iBone], R.m_Limits[iBone].m_Frame)); pBad) return pBad;
                    if (auto* pOld = D.findJointOverride(BoneName)) *pOld = O; else D.m_JointOverrides.push_back(O);
                    if (bMirror)
                    {
                        const auto R2 = xskeleton_joints::Resolve(D, Names, Parents, Rest);
                        if (auto E = MirrorInto(D, R2, Names, Parents, Rest, iBone, bForce, Note); !E.empty()) return E;
                    }
                    return {};
                });
                if (!Err.empty()) return std::format("JointSet: {}", Err);
                const auto R3 = xskeleton_joints::Resolve(*pDesc, Names, Parents, Rest);
                return std::format("JointSet: {} = {}{}", BoneName, xskeleton_joints::Describe(R3.m_Limits[iBone]), Note);
            }
            case joint_cmd::kind::reset:
            {
                std::vector<std::string_view> Views(Names.begin(), Names.end());
                const int Other = bMirror ? xanimation::FindMirrorBone(Views, iBone) : -1;
                const auto Err = CommitJointEdit(std::format("Joint limit reset {}", BoneName), [&](desc& D) -> std::string
                {
                    auto& V = D.m_JointOverrides;
                    V.erase(std::remove_if(V.begin(), V.end(), [&](const auto& O) { return O.m_BoneName == BoneName || (Other >= 0 && O.m_BoneName == Names[Other]); }), V.end());
                    return {};
                });
                if (!Err.empty()) return std::format("JointReset: {}", Err);
                const auto R3 = xskeleton_joints::Resolve(*pDesc, Names, Parents, Rest);
                return std::format("JointReset: {} = {} ({})", BoneName, xskeleton_joints::Describe(R3.m_Limits[iBone]), R3.m_Source[iBone]);
            }
            case joint_cmd::kind::mirror:
            {
                std::string Note;
                const auto Err = CommitJointEdit(std::format("Joint limit mirror {}", BoneName), [&](desc& D) { return MirrorInto(D, R, Names, Parents, Rest, iBone, bForce, Note); });
                return Err.empty() ? std::format("JointMirror: {} mirrored to the other side{}", BoneName, Note) : std::format("JointMirror: {}", Err);
            }
            case joint_cmd::kind::review:
            {
                std::vector<std::string_view> Views(Names.begin(), Names.end());
                const int Other = bMirror ? xanimation::FindMirrorBone(Views, iBone) : -1;
                std::string By; GetArg(Cmd.m_Parser, Cmd.m_hG, By);
                const bool ByUser = xstrtool::findI(By, "user") == 0;
                const auto Err = CommitJointEdit(std::format("Joint limit reviewed {}", BoneName), [&](desc& D) -> std::string
                {
                    for (int b : { iBone, Other })
                    {
                        if (b < 0) continue;
                        xskeleton_desc::joint_override* pO = D.findJointOverride(Names[b]);
                        if (!pO)    // reviewing a preset joint keeps what was reviewed: its values are copied in
                        {
                            xskeleton_desc::joint_override O; O.m_BoneName = Names[b]; O.m_Source = xskeleton_desc::joint_source::PRESET;
                            xskeleton_joints::SetOverrideFields(O, R.m_Limits[b], false);
                            O.m_Provenance = std::format("{} ({})", xskeleton_joints::ProfileName(D.m_JointProfile), R.m_Source[b]);
                            D.m_JointOverrides.push_back(O); pO = &D.m_JointOverrides.back();
                        }
                        pO->m_Review = xskeleton_desc::joint_review::REVIEWED;
                        pO->m_ReviewedHash = xskeleton_joints::ReviewHash(*pO);
                        const char* pBy = ByUser ? "reviewed in the editor" : "reviewed from the console";
                        if (pO->m_Provenance.find(pBy) == std::string::npos) pO->m_Provenance += pO->m_Provenance.empty() ? std::string(pBy) : std::string("; ") + pBy;
                    }
                    return {};
                });
                return Err.empty() ? std::format("JointReview: {}{} reviewed", BoneName, Other >= 0 ? " and " + Names[Other] : "") : std::format("JointReview: {}", Err);
            }
            }
            return {};
        }

        std::string RunQuery(query_cmd& Cmd) noexcept
        {
            auto* pSkeleton = Skeleton();
            switch (Cmd.m_Kind)
            {
            case query_cmd::kind::try_limbs: return TryYourBestLimbs();
            case query_cmd::kind::list_bones:
            {
                if (!pSkeleton) return "ListBones: no compiled skeleton (compile it first)";
                std::string Text;
                const auto Bones = pSkeleton->getBones();
                for (int i = 0; i < int(Bones.size()); ++i)
                {
                    const auto Raw = RawName(*pSkeleton, i);
                    Text += std::format("{}: {} (raw {}) parent {}{}{}{}", i, EffectiveName(*pSkeleton, i), Raw, int(Bones[i].m_iParent)
                        , Bones[i].m_Flags.m_bVirtual ? " virtual" : "", Bones[i].m_Flags.m_bSocket ? " socket" : "", m_Selected.count(i) ? " selected" : "");
                    Text += std::format(" LOD{}", GetBoneLODLevel(*pSkeleton, i));
                    if (auto* pDesc = Desc()) if (const auto* pOverride = FindBoneOverride(pDesc->m_RootBone, Raw); pOverride && pOverride->m_bDeleteBone) Text += " (marked for deletion)";
                    Text += '\n';
                }
                return Text;
            }
            case query_cmd::kind::select_bones:
            {
                if (!pSkeleton) return "SelectBones: no compiled skeleton";
                std::string Text, Add;
                if (!xeditor::cmd_util::GetArg(Cmd.m_Parser, Cmd.m_hBones, Text)) return "SelectBones: bad arguments";
                const bool bAdd = xeditor::cmd_util::GetArg(Cmd.m_Parser, Cmd.m_hAdd, Add) && Add == "true";
                std::set<int> Found;
                for (auto& Name : SplitLines(Text))
                {
                    int iFound = -1;
                    for (int i = 0; i < int(pSkeleton->getBones().size()) && iFound < 0; ++i) if (RawName(*pSkeleton, i) == Name || DisplayName(*pSkeleton, i) == Name) iFound = i;
                    if (iFound < 0) return std::format("SelectBones: no compiled bone '{}'", Name);
                    Found.insert(iFound);
                }
                if (!bAdd) m_Selected.clear();
                m_Selected.insert(Found.begin(), Found.end());
                m_iAnchor = Found.empty() ? -1 : *Found.begin();
                return std::format("SelectBones: {} selected", m_Selected.size());
            }
            case query_cmd::kind::clear_selection:
                m_Selected.clear(); m_iAnchor = -1;
                return "ClearSelection: done";
            case query_cmd::kind::list_layers:
            {
                auto* pDesc = Desc();
                if (!pDesc) return "ListLayers: nothing loaded";
                std::string Text;
                for (auto& Group : pDesc->m_MaskGroups) Text += std::format("{}: {} bone(s)\n", Group.m_Name, Group.m_Entries.size());
                return Text.empty() ? "(no mask layers)" : Text;
            }
            }
            return {};
        }

        //----------------------------------------------------------------------------------------
        // The bone hierarchy: every imported bone, edited through commands
        //----------------------------------------------------------------------------------------

        static void CenterNextCheckbox() noexcept
        {
            const float Width = ImGui::GetContentRegionAvail().x, Box = ImGui::GetFrameHeight();
            if (Width > Box) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (Width - Box) * 0.5f);
        }

        // Why a bone is deleted, if it is: by hand (its Delete tick), or by a skeleton-wide rule the compiler applies (an unused rig bone with
        // DropUnusedRig on, an Auto leftover of unknown kind with UnknownBones Delete) - one deletion, shown one way. nullptr: not deleted.
        const char* DeletedBy(const std::string& Raw, const xskeleton_desc::bone* pOverride) const noexcept
        {
            if (pOverride && pOverride->m_bDeleteBone) return "deleted by you (its Delete box)";
            if (pOverride && pOverride->m_bKeepBone) return nullptr;      // (kept by the user: the rules never override it)
            // the compile says which rule left it out (details DroppedBy): never re-derived here (the rule keeps the root chain, sockets, intents)
            for (std::size_t k = 0; k < m_Details.m_BoneList.size() && k < m_Details.m_DroppedBy.size(); ++k)
                if (m_Details.m_BoneList[k] == Raw)
                {
                    if (m_Details.m_DroppedBy[k] == "DropUnusedRig") return "deleted automatically: a rig bone with nothing animated under it (the skeleton's DropUnusedRig is on)";
                    if (m_Details.m_DroppedBy[k] == "UnknownBones")  return "deleted automatically: Auto could not tell what it is (the skeleton's UnknownBones is Delete)";
                    break;
                }
            return nullptr;
        }

        // The rows of the shared bone tree (xskeleton_bone_tree.h) from the source hierarchy: folded and pending-delete bones stay visible
        void BuildBoneRows(const xskeleton::skeleton& Skeleton, const std::unordered_map<std::string, int>& Compiled, const xskeleton_desc::details::bone& Node, int iParent, int ParentLOD) noexcept
        {
            const auto& D = *Desc();
            const std::string& Raw = Node.m_Name;
            const auto It = Compiled.find(Raw);
            const int iBone = It == Compiled.end() ? -1 : It->second;
            const auto* pOverride = FindBoneOverride(D.m_RootBone, Raw);
            const char* pDeleted = iBone == -1 || (pOverride && pOverride->m_bDeleteBone) ? DeletedBy(Raw, pOverride) : nullptr;     // (a compiled bone is not deleted, whatever the rules say: the compile has not run yet)
            const bool bDelete = pDeleted != nullptr, bVirtual = pOverride && pOverride->m_Type == xskeleton_desc::bone_type::VIRTUAL;
            const bool bFolded = iBone == -1 && !bDelete && !Compiled.empty();      // a source node the compiler folded into the joints below it
            xskeleton_editor::bone_tree::row R;
            R.m_Name = Raw; R.m_iParent = iParent; R.m_iBone = iBone;
            R.m_Label = pOverride && !pOverride->m_Rename.empty() ? pOverride->m_Rename : StripVBoneTag(Raw);
            if (pOverride && pOverride->m_LODLevel > 0) R.m_Label += std::format("  [LOD{}]", pOverride->m_LODLevel);
            if (iBone != -1) if (const int Eff = GetBoneLODLevel(Skeleton, iBone); Eff != (pOverride ? pOverride->m_LODLevel : 0)) R.m_Label += std::format("  (compiled: LOD{})", Eff);
            if (bDelete) R.m_Label += pOverride && pOverride->m_bDeleteBone ? std::string("  (pending delete)") : std::string("  (deleted automatically)");
            if (bFolded) R.m_Label += "  (source only - folded at compile)";
            R.m_TextColor = bDelete ? IM_COL32(255, 90, 90, 255) : bVirtual ? IM_COL32(255, 180, 84, 255) : bFolded ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : 0;
            const int Row = int(m_BoneRows.size());
            m_BoneRows.push_back(std::move(R)); m_BoneRowLOD.push_back(ParentLOD);
            const int Effective = std::max(ParentLOD, pOverride ? pOverride->m_LODLevel : 0);
            for (auto& Child : Node.m_Children) BuildBoneRows(Skeleton, Compiled, Child, Row, Effective);
        }

        // What the Skeleton editor adds to a shared tree row: the intent icon, rename, the context menu, the Sock/Virt/Del/LOD/Weight columns
        // The Kind cell (R170, Tomas 2026-11-27): the bone's kind as an icon, what it means on hover, a click picks it
        void BoneRowKind(const xskeleton::skeleton& Skeleton, int Row, std::string& Pending) noexcept
        {
            ImGui::TableSetColumnIndex(0);
            const auto& R = m_BoneRows[Row];
            const int K = R.m_iBone >= 0 && R.m_iBone < int(m_Kinds.size()) ? m_Kinds[std::size_t(R.m_iBone)] : 0;
            const float  S   = ImGui::GetTextLineHeight();
            const auto&  Col = ImGui::GetCurrentTable()->Columns[0];          // (the column's own edges: the tree's indent reaches every column)
            const ImVec2 Min(Col.WorkMinX, ImGui::GetCursorScreenPos().y);
            ImGui::SetCursorScreenPos(Min);
            ImGui::PushID(R.m_Name.c_str());
            const bool bClick = ImGui::InvisibleButton("##kind", ImVec2(std::max(S, Col.WorkMaxX - Col.WorkMinX), S));
            auto& DL = *ImGui::GetWindowDrawList();
            const ImVec2 C(Min.x + ImGui::GetItemRectSize().x * 0.5f, Min.y + S * 0.5f); const float r = S * 0.36f;
            switch (resolved_kind(K))
            {
            case resolved_kind::REGULAR: DL.AddQuadFilled(ImVec2(C.x, C.y - r), ImVec2(C.x + r, C.y), ImVec2(C.x, C.y + r), ImVec2(C.x - r, C.y), KindColor(resolved_kind::REGULAR)); break;    // a solid diamond: a bone
            case resolved_kind::VIRTUAL: DL.AddCircle(C, r, KindColor(resolved_kind::VIRTUAL), 12, 2.0f); break;                                                                                // a hollow ring: nothing behind it but code
            case resolved_kind::RIG:     DL.AddRectFilled(ImVec2(C.x - r, C.y - r), ImVec2(C.x + r, C.y + r), KindColor(resolved_kind::RIG), 2.0f); break;                                    // a square: a control
            default: { const ImVec2 P[4] = { ImVec2(C.x, C.y - r), ImVec2(C.x + r, C.y), ImVec2(C.x, C.y + r), ImVec2(C.x - r, C.y) }; for (int e = 0; e < 4; ++e) { const ImVec2 A = P[e], B = P[(e + 1) & 3]; DL.AddLine(A, ImVec2((A.x * 2 + B.x) / 3, (A.y * 2 + B.y) / 3), IM_COL32(170, 170, 170, 255), 1.5f); DL.AddLine(ImVec2((A.x + B.x * 2) / 3, (A.y + B.y * 2) / 3), B, IM_COL32(170, 170, 170, 255), 1.5f); } } break;      // a dashed diamond: not known yet
            }
            if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", g_KindHelp[K]);
            if (bClick) ImGui::OpenPopup("##kindmenu");
            if (ImGui::BeginPopup("##kindmenu"))
            {
                const auto Targets = EditTargets(Skeleton, R.m_iBone, R.m_Name);
                static constexpr std::pair<resolved_kind, const char*> Items[] { {resolved_kind::REGULAR, "bone"}, {resolved_kind::VIRTUAL, "virtual"}, {resolved_kind::RIG, "rig"}, {resolved_kind::UNKNOWN, "unknown"} };
                for (auto& [V, pArg] : Items)
                {
                    if (ImGui::MenuItem(g_KindNames[int(V)], nullptr, int(V) == K)) Pending = std::format("SetBone -Bones {} -Kind {}", Targets, pArg);
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", g_KindHelp[int(V)]);
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }

        void BoneRowExtras(const xskeleton::skeleton& Skeleton, int Row, int iLayer, std::string& Pending) noexcept
        {
            auto& D = *Desc();
            const auto& R = m_BoneRows[Row];
            const std::string& Raw = R.m_Name; const int iBone = R.m_iBone, ParentLOD = m_BoneRowLOD[Row];
            const auto* pOverride = FindBoneOverride(D.m_RootBone, Raw);
            const std::string Name = pOverride && !pOverride->m_Rename.empty() ? pOverride->m_Rename : StripVBoneTag(Raw);
            const bool bSelected = iBone != -1 && m_Selected.count(iBone);
            const bool bHandDelete = pOverride && pOverride->m_bDeleteBone;
            if (ImGui::IsItemHovered()) if (const char* pWhy = (bHandDelete || R.m_iBone == -1) ? DeletedBy(Raw, pOverride) : nullptr) xeditor::hint::Text("%s.%s", pWhy, bHandDelete ? " Untick Delete to keep it." : " Untick its Delete box to keep it (your choice wins over the rule).");
            const bool bRuleDelete = !bHandDelete && R.m_iBone == -1 && DeletedBy(Raw, pOverride) != nullptr;      // (left out by DropUnusedRig / UnknownBones Delete)
            const bool bDelete = bHandDelete || bRuleDelete, bVirtual = pOverride && pOverride->m_Type == xskeleton_desc::bone_type::VIRTUAL, bExpose = pOverride && pOverride->m_bExpose;
            const bool bRenaming = m_RenamingBone == Raw;

            // The bone's intent: its icon at the end of the name cell (dimmed while only suggested), spelled out on hover
            {
                const auto OvIntent = pOverride ? pOverride->m_Intent : xskeleton_desc::bone_intent::AUTO;
                const auto Intent   = xskeleton_desc::ResolveIntent(OvIntent, Raw);
                if (Intent != xskeleton::intent::NONE)
                {
                    const bool   bSuggested = OvIntent == xskeleton_desc::bone_intent::AUTO;
                    const float  Size       = ImGui::GetTextLineHeight();
                    const ImVec2 Min(ImGui::GetItemRectMax().x - Size - 4.0f, ImGui::GetItemRectMin().y + (ImGui::GetItemRectSize().y - Size) * 0.5f);
                    xskeleton_editor::DrawIntentIcon(*ImGui::GetWindowDrawList(), Min, Size, Intent, bSuggested);
                    if (ImGui::IsMouseHoveringRect(Min, ImVec2(Min.x + Size, Min.y + Size)))
                        xeditor::hint::Text("%s%s", xskeleton::intent_help_v[static_cast<int>(Intent)], bSuggested ? "\n(suggested from the name - right click to accept or change)" : "");
                }
            }

            if (bRenaming)
            {
                ImGui::SameLine();
                static char Buffer[128];
                if (m_bRenameStarted) { std::snprintf(Buffer, sizeof(Buffer), "%s", m_RenameBuffer.c_str()); ImGui::SetKeyboardFocusHere(); m_bRenameStarted = false; }
                ImGui::PushID(Raw.c_str());
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool bEnter = ImGui::InputText("##rename", Buffer, sizeof(Buffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                if (bEnter || ImGui::IsItemDeactivatedAfterEdit())
                {
                    Pending = std::format("SetBone -Bones {} -Rename {}", xeditor::Quote(Raw), xeditor::Quote(std::string(Buffer)));
                    m_RenamingBone.clear();
                }
                else if (ImGui::IsItemDeactivated()) m_RenamingBone.clear();
                ImGui::PopID();
            }
            else if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { m_RenamingBone = Raw; m_bRenameStarted = true; m_RenameBuffer = Name; }

            ImGui::PushID(Raw.c_str());
            if (ImGui::BeginPopupContextItem("BoneRowContextMenu"))
            {
                if (iBone != -1 && !bSelected) Select(iBone, false, false);
                const auto Targets = EditTargets(Skeleton, iBone, Raw);
                if (ImGui::MenuItem("Rename")) { m_RenamingBone = Raw; m_bRenameStarted = true; m_RenameBuffer = Name; }
                if (ImGui::MenuItem(bVirtual ? "Mark as Normal Bone" : "Mark as Virtual Bone")) Pending = std::format("SetBone -Bones {} -Virtual {}", Targets, bVirtual ? "false" : "true");
                if (ImGui::MenuItem(bDelete  ? "Unmark Deletion"     : "Mark for Deletion"))    Pending = bRuleDelete ? std::format("SetBone -Bones {} -Keep true", Targets) : std::format("SetBone -Bones {} -Delete {}",  Targets, bDelete  ? "false" : "true");
                if (pOverride && pOverride->m_bKeepBone && ImGui::MenuItem("Let the Skeleton's Rules Decide")) Pending = std::format("SetBone -Bones {} -Keep false", Targets);
                if (ImGui::MenuItem(bExpose  ? "Unexpose Socket"     : "Expose as Socket"))     Pending = std::format("SetBone -Bones {} -Expose {}",  Targets, bExpose  ? "false" : "true");
                if (ImGui::BeginMenu("Intent"))
                {
                    using bi = xskeleton_desc::bone_intent;
                    const auto Cur       = pOverride ? pOverride->m_Intent : bi::AUTO;
                    const auto Suggested = xskeleton::SuggestIntent(Raw);
                    const std::string AutoLabel = std::format("Auto (suggested: {})", xskeleton::intent_names_v[static_cast<int>(Suggested)]);
                    static constexpr std::pair<bi, const char*> Items[] { {bi::NONE, "none"}, {bi::MOTION, "motion"}, {bi::FACING, "facing"}, {bi::LOOK_AT, "lookat"}, {bi::IK_TARGET, "iktarget"} };
                    if (ImGui::MenuItem(AutoLabel.c_str(), nullptr, Cur == bi::AUTO)) Pending = std::format("SetBone -Bones {} -Intent auto", Targets);
                    ImGui::Separator();
                    for (auto& [Value, pArg] : Items)
                    {
                        const auto Resolved = xskeleton_desc::ResolveIntent(Value, Raw);
                        if (ImGui::MenuItem(xskeleton::intent_names_v[static_cast<int>(Resolved)], nullptr, Cur == Value)) Pending = std::format("SetBone -Bones {} -Intent {}", Targets, pArg);
                        if (ImGui::IsItemHovered() && Resolved != xskeleton::intent::NONE) xeditor::hint::Text("%s", xskeleton::intent_help_v[static_cast<int>(Resolved)]);
                    }
                    ImGui::EndMenu();
                }
                if (iBone >= 0 && ImGui::BeginMenu("IK")) { IKBoneMenu(iBone, Pending); ImGui::EndMenu(); }      // (R195: the mapping is edited on the bones)
                if (ImGui::MenuItem("Match Children's LOD to This Bone")) Pending = std::format("MatchLOD -Bones {}", Targets);
                if (iLayer >= 0 && ImGui::MenuItem("Match Children's Active Layer Weight to This Bone"))
                    Pending = std::format("SetMaskWeight -Layer {} -Bones {} -Weight {} -Children true", xeditor::Quote(D.m_MaskGroups[iLayer].m_Name), Targets, GetMaskWeight(D, iLayer, Raw));
                ImGui::EndPopup();
            }
            ImGui::PopID();

            auto Check = [&](int Column, const char* pId, bool bValue, const char* pOption)
            {
                ImGui::TableSetColumnIndex(Column);
                ImGui::PushID(Raw.c_str());
                CenterNextCheckbox();
                bool V = bValue;
                if (ImGui::Checkbox(pId, &V)) Pending = std::format("SetBone -Bones {} -{} {}", EditTargets(Skeleton, iBone, Raw), pOption, V ? "true" : "false");
                ImGui::PopID();
            };
            Check(2, "##expose",  bExpose,  "Expose");
            if (bRuleDelete)
            {   // ticked by a rule: unticking keeps the bone (its Kind becomes Bone, which the rule leaves alone)
                ImGui::TableSetColumnIndex(3); ImGui::PushID(Raw.c_str()); CenterNextCheckbox();
                bool V = true;
                if (ImGui::Checkbox("##delete", &V) && !V) Pending = std::format("SetBone -Bones {} -Keep true", EditTargets(Skeleton, iBone, Raw));
                if (ImGui::IsItemHovered()) xeditor::hint::Text("%s. Untick to keep it (your choice wins over the rule).", DeletedBy(Raw, pOverride));
                ImGui::PopID();
            }
            else if (bHandDelete)
            {
                Check(3, "##delete", true, "Delete");
                if (ImGui::IsItemHovered()) xeditor::hint::Text("deleted by you. Untick to keep it.");
            }
            else Check(3, "##delete",  bDelete,  "Delete");

            ImGui::TableSetColumnIndex(4);
            {
                int Cur = pOverride ? pOverride->m_LODLevel : 0;
                ImGui::PushID(Raw.c_str());
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputInt("##lod", &Cur, 1, 1))
                    Pending = std::format("SetBone -Bones {} -LOD {}", EditTargets(Skeleton, iBone, Raw), std::max(ParentLOD, Cur));     // a value below the parent's is what the compiler overrides
                ImGui::PopID();
            }
            if (m_EditMode == edit_ik_v)
            {   // IK: what this bone is to IK; a click opens the same IK menu as the right-click (R195)
                ImGui::TableSetColumnIndex(5);
                const std::string& Role = iBone >= 0 && iBone < int(m_IKRole.size()) ? m_IKRole[std::size_t(iBone)] : std::string();
                ImGui::PushID(Raw.c_str());
                {   // R203: first, included (filled dot, the default) or excluded (hollow, crossed); a click toggles it (one undo step)
                    const bool bEx = IKExcluded(iBone);
                    const float H = ImGui::GetTextLineHeight();
                    const ImVec2 P = ImGui::GetCursorScreenPos();
                    if (ImGui::InvisibleButton("##ikin", ImVec2(H, H)) && iBone >= 0) Pending = SetIKExcludeCmd(iBone, !bEx);
                    const ImVec2 C(P.x + H * 0.5f, P.y + H * 0.5f); const float R = H * 0.3f;
                    auto* pDL = ImGui::GetWindowDrawList();
                    if (bEx) { pDL->AddCircle(C, R, IM_COL32(150, 150, 150, 255), 0, 1.5f); pDL->AddLine(ImVec2(C.x - R, C.y + R), ImVec2(C.x + R, C.y - R), IM_COL32(150, 150, 150, 255), 1.5f); }
                    else pDL->AddCircleFilled(C, R, IM_COL32(120, 220, 120, 255));
                    if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", bEx ? "Excluded: the full-body IK leaves this bone still. Click to include it" : "Included: the full-body IK may turn this bone (the default). Click to exclude it");
                    ImGui::SameLine(0, 4);
                }
                if (!Role.empty()) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(m_IKColors[std::size_t(iBone)]));
                if (ImGui::Selectable(Role.empty() ? "-##ik" : (Role + "##ik").c_str(), false) && iBone >= 0) ImGui::OpenPopup("IKCell");
                if (!Role.empty()) ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", Role.empty() ? "Not in IK. Click: make it the body bone, a limb's start or end, or a new limb" : "Click to change what this bone is to IK");
                if (ImGui::BeginPopup("IKCell")) { IKBoneMenu(iBone, Pending); ImGui::EndPopup(); }
                ImGui::PopID();
            }
            if (iLayer >= 0)
            {
                ImGui::TableSetColumnIndex(m_EditMode == edit_ik_v ? 6 : 5);
                float Weight = GetMaskWeight(D, iLayer, Raw);
                ImGui::PushID(Raw.c_str());
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputFloat("##mask", &Weight, 0.0f, 0.0f, "%.2f"))
                    Pending = std::format("SetMaskWeight -Layer {} -Bones {} -Weight {}", xeditor::Quote(D.m_MaskGroups[iLayer].m_Name), EditTargets(Skeleton, iBone, Raw), std::clamp(Weight, 0.0f, 1.0f));
                ImGui::PopID();
            }
        }

        void RenderHierarchy() noexcept
        {
            auto* pDesc = Desc();
            auto* pSkeleton = Skeleton();
            if (!pDesc) return;
            if (!pSkeleton) { ImGui::TextWrapped("%s", m_ErrorMessage.empty() ? "Nothing to show." : m_ErrorMessage.c_str()); return; }
            if (m_Details.m_RootBone.m_Name.empty()) { ImGui::TextDisabled("No bone information yet: compile the skeleton."); return; }

            if (m_bTemplateStale) { m_bTemplateStale = false; ComputePoses(*pSkeleton); }
            m_SetupInspector.Show();
            ImGui::Text("%d bones", int(pSkeleton->getBones().size()));
            const int iLayer = pDesc->findMaskGroup(m_Settings.m_ActiveLayer);
            if (ImGui::BeginCombo("Layer", m_Settings.m_ActiveLayer.empty() ? "None" : m_Settings.m_ActiveLayer.c_str()))
            {
                if (ImGui::Selectable("None", m_Settings.m_ActiveLayer.empty())) m_Settings.m_ActiveLayer.clear();
                for (auto& G : pDesc->m_MaskGroups) if (ImGui::Selectable(G.m_Name.c_str(), G.m_Name == m_Settings.m_ActiveLayer)) m_Settings.m_ActiveLayer = G.m_Name;
                ImGui::Separator();
                if (ImGui::Selectable("+ Create New Layer"))           // auto-named (Layer1, Layer2...): the rename box beside the combo retypes it at once
                {
                    const auto Before = pDesc->m_MaskGroups.size();
                    m_Undo.Execute("AddMaskLayer");
                    if (pDesc->m_MaskGroups.size() > Before) m_Settings.m_ActiveLayer = pDesc->m_MaskGroups.back().m_Name;
                }
                if (!m_Settings.m_ActiveLayer.empty() && ImGui::Selectable("Delete Active Layer"))
                {
                    m_Undo.Execute(std::format("RemoveMaskLayer -Layer {}", xeditor::Quote(m_Settings.m_ActiveLayer)));
                    m_Settings.m_ActiveLayer.clear();
                }
                ImGui::EndCombo();
            }
            if (!m_Settings.m_ActiveLayer.empty() && pDesc->findMaskGroup(m_Settings.m_ActiveLayer) < 0) m_Settings.m_ActiveLayer.clear();     // (renamed or removed elsewhere, or undone)
            if (!m_Settings.m_ActiveLayer.empty())
            {
                if (m_LayerNameFor != m_Settings.m_ActiveLayer) { std::snprintf(m_LayerName, sizeof(m_LayerName), "%s", m_Settings.m_ActiveLayer.c_str()); m_LayerNameFor = m_Settings.m_ActiveLayer; }
                ImGui::SameLine(); ImGui::SetNextItemWidth(160.0f);
                if ((ImGui::InputText("##RenameMaskLayer", m_LayerName, sizeof(m_LayerName), ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit())
                    && m_LayerName[0] && m_Settings.m_ActiveLayer != m_LayerName)
                {
                    if (m_Undo.Execute(std::format("RenameMaskLayer -Layer {} -To {}", xeditor::Quote(m_Settings.m_ActiveLayer), xeditor::Quote(std::string(m_LayerName)))).empty())
                        m_Settings.m_ActiveLayer = m_LayerNameFor = m_LayerName;
                }
                if (ImGui::IsItemHovered()) xeditor::hint::Text("The active layer's name: type a new one and press Enter");
            }
            ImGui::Separator();

            std::unordered_map<std::string, int> Compiled;
            for (int i = 0; i < int(pSkeleton->getBones().size()); ++i) Compiled[RawName(*pSkeleton, i)] = i;
            m_BoneRows.clear(); m_BoneRowLOD.clear();
            BuildBoneRows(*pSkeleton, Compiled, m_Details.m_RootBone, -1, 0);
            m_BoneTree.Follow(m_BoneRows, m_Selected, m_iHovered);      // a bone hovered or selected in the 3D view is brought into the tree's view
            UpdateIKMap();

            std::string Pending;
            const bool bIKCol = m_EditMode == edit_ik_v;      // (R197: the IK mode adds the IK column)
            if (ImGui::BeginTable("##Bones", 5 + (bIKCol ? 1 : 0) + (iLayer >= 0 ? 1 : 0), ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
            {
                ImGui::TableSetupScrollFreeze(0, 1);
                const ImGuiTableColumnFlags Bones = ImGuiTableColumnFlags_WidthFixed | (bIKCol ? ImGuiTableColumnFlags_Disabled : 0);      // (what the Bones mode edits: left out beside the IK column, or no room is left for the name)
                ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 34.0f);
                ImGui::TableSetupColumn("Bone", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Sock", Bones, 34.0f);
                ImGui::TableSetupColumn("Del",  Bones, 34.0f);
                ImGui::TableSetupColumn("LOD",  Bones, 80.0f);
                if (bIKCol) ImGui::TableSetupColumn("IK", ImGuiTableColumnFlags_WidthFixed, 110.0f);      // what the bone is to IK (R195: the tree carries the mapping)
                if (iLayer >= 0) ImGui::TableSetupColumn("Weight", ImGuiTableColumnFlags_WidthFixed, 70.0f);
                ImGui::TableHeadersRow();
                xskeleton_editor::bone_tree::hooks H;
                H.m_Select    = [this](int iBone, bool bCtrl, bool bShift) { Select(iBone, bCtrl, bShift); };
                H.m_HideLabel = [this](int Row) { return m_RenamingBone == m_BoneRows[Row].m_Name; };
                H.m_AfterItem = [&](int Row, bool) { BoneRowExtras(*pSkeleton, Row, iLayer, Pending); };
                H.m_BeforeItem = [&](int Row) { BoneRowKind(*pSkeleton, Row, Pending); };
                m_BoneTree.m_TreeColumn = 1;
                m_BoneTree.Render(m_BoneRows, m_Selected, m_iHovered, H);
                ImGui::EndTable();
            }
            if (!Pending.empty()) xeditor::Run(m_Undo, Pending);
        }

        //----------------------------------------------------------------------------------------
        // The 3D view
        //----------------------------------------------------------------------------------------

        void RenderViewport() noexcept
        {
            m_CameraToolbar.Render(ImGui::GetContentRegionAvail(), m_Scene.m_State, [this] { RenderViewportBody(); }
                                  , [this](bool) { (void)EditModeCombo(); return true; }      // (R197: the mode leads the toolbar of the view where the editing happens)
                                  , [this](bool bHorizontal, float ButtonHeight)
                                    {
                                        xeditor::scale_reference::Button(bHorizontal, ButtonHeight, &m_Scene.m_Distance);
                                        xeditor::transform_gizmo::Buttons(m_Gizmo, bHorizontal, ButtonHeight);
                                    });
        }

        void RenderViewportBody() noexcept
        {
            auto* pHost   = xeditor::host::current();
            auto* pWindow = pHost ? pHost->find<xgpu::window>() : nullptr;
            const ImVec2 Avail = ImGui::GetContentRegionAvail();
            const ImVec2 Min   = ImGui::GetCursorScreenPos();
            xeditor::transform_gizmo::layer GizmoLayer(m_Gizmo, *ImGui::GetWindowDrawList());     // the gizmo over all of it
            ImGui::GetWindowDrawList()->AddRectFilled(Min, ImVec2(Min.x + Avail.x, Min.y + Avail.y), IM_COL32(115, 115, 115, 255));

            // The gizmo (W E R) on the descriptor's PreTransform, before the view's button: while it is hovered a Dummy stands in for the button
            // (the camera and the keys still work, a click is the gizmo's, not a pick), and only its drag keeps the camera out
            bool bGizmo = false;
            namespace tg = xeditor::transform_gizmo;
            if (m_bJointsMode && m_bPullHeld && m_PullEff >= 0 && m_PullEff < int(m_FrozenView.size()) && m_Gizmo.m_Tool >= tg::TOOL_MOVE)
            {   // item 3 (Tomas 2026-12-01, "T and R"): in a test pose the view's gizmo is the held target's - W moves it, E turns it (and R:
                // a target has no scale, so R turns it too): a full rotation asked of the bone, solved like the twist (limits, pins kept)
                GizmoLayer.m_S.m_Splitter.SetCurrentChannel(&GizmoLayer.m_DL, 1);
                xmath::fmat4 M(xmath::fvec3(1, 1, 1), m_bPullRot ? m_PullRot : PullEffRotation(), m_PullTargetView);
                const auto R = tg::Manipulate(m_Gizmo, m_Scene.m_View, Min, Avail, M);
                GizmoLayer.m_S.m_Splitter.SetCurrentChannel(&GizmoLayer.m_DL, 0);
                if (R.m_bChanged)
                {
                    if (m_Gizmo.m_Tool == tg::TOOL_MOVE) m_PullPlane = m_PullTargetView = M.ExtractPosition();
                    else { m_PullRot = M.ExtractRotation().NormalizeSafeCopy(); m_bPullRot = true; m_PullTwist = 0; }
                    SolvePull(ViewScale());
                }
                bGizmo = R.m_bInteracting;
            }
            else if (auto* pDesc = Desc(); pDesc && m_bReady && pWindow && Skeleton())
            {
                const float S = ViewScale();
                bGizmo = xeditor::transform_gizmo::Run(m_Gizmo, *this, GizmoLayer, m_Scene.m_View, Min, Avail, xeditor::transform_gizmo::TargetOf(pDesc->m_PreTransform)
                                                     , xmath::fmat4::fromScale(xmath::fvec3(S, S, S)));
            }
            if (bGizmo) ImGui::Dummy(Avail);
            else        ImGui::InvisibleButton("##SkeletonViewport", Avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
            const bool bHovered = ImGui::IsItemHovered() && !bGizmo;
            if (!xeditor::transform_gizmo::Dragging() && !m_bPulling && !m_bTwisting && !m_bSwiveling && !(m_bJointsMode && (m_bPullHover || m_bTwistHover || m_bSwivelHover || m_PinHover >= 0 || m_JHandleHover >= 0 || m_JDrag >= 0)))
            {
                xeditor::PreviewGestures();
                m_Scene.HandleInput();
            }

            auto* pSkeleton = Skeleton();
            if (!m_bReady || !pWindow) { ImGui::SetCursorScreenPos(Min); ImGui::TextDisabled("The 3D view needs a GPU device (open from the editor)."); return; }
            if (!pSkeleton) { ImGui::SetCursorScreenPos(Min); ImGui::TextWrapped("%s", m_ErrorMessage.empty() ? "Nothing to show." : m_ErrorMessage.c_str()); return; }

            // "Resize skeleton to 1m" scales the view only, never the asset
            if (m_Settings.m_bNormalizeSize != m_bLastNormalize) { m_bLastNormalize = m_Settings.m_bNormalizeSize; m_Scene.m_bReframe = true; }
            const float Scale = ViewScale();
            m_Scene.m_Radius = m_Radius * Scale;
            m_Scene.m_Center = m_Center * Scale;
            const auto& Src = m_Settings.m_Pose == pose_mode::BIND ? m_WorldBind : m_WorldFrozen;
            m_Scaled = Src;
            // The PreTransform being edited (the gizmo, the inspector), before it is compiled: the compiled bones moved from the one they were compiled with
            if (auto* pDesc = Desc())
            {
                // (the pose moves from the corrections it was compiled with to the ones it has now)
                namespace tg = xeditor::transform_gizmo;
                // (the bind pose is moved by the PreTransform alone; the frozen pose by both: the PostTransform is for the frozen pose and the animations)
                const bool  bBind = m_Settings.m_Pose == pose_mode::BIND;
                const auto  Same = m_Compiled == tg::PreOf(pDesc->m_PreTransform) && (bBind || m_CompiledPost == tg::PreOf(pDesc->m_PostTransform));
                const auto  Was  = tg::Matrix(m_Compiled) * (bBind ? xmath::fmat4::fromIdentity() : tg::Matrix(m_CompiledPost));
                const auto  Now  = tg::Matrix(tg::PreOf(pDesc->m_PreTransform)) * (bBind ? xmath::fmat4::fromIdentity() : tg::Matrix(tg::PreOf(pDesc->m_PostTransform)));
                const xmath::fmat4 Pending = Same ? xmath::fmat4::fromIdentity() : Now * Was.Inverse();
                if (!Same)
                    for (auto& W : m_Scaled)
                    {
                        const xmath::fvec3 P = Pending * W.m_Position;
                        const auto Dir = [&](const xmath::fvec3& V) { const xmath::fvec3 D = Pending * (W.m_Position + V) - P; return D.Length() > 1.0e-12f ? D.NormalizeCopy() * V.Length() : V; };
                        W.m_Right    = Dir(W.m_Right);
                        W.m_Up       = Dir(W.m_Up);
                        W.m_Position = P;
                    }
            }
            for (auto& W : m_Scaled) W.m_Position = W.m_Position * Scale;
            if (m_bJointsMode) ApplyJointPose(Scale);
            else if (m_Settings.m_bShowSkin) { const bool bTest = m_bTestPose; m_bTestPose = false; ApplyJointPose(Scale); m_bTestPose = bTest; }     // (the preview skin needs the rest pose in every mode: it drew only in Constraints mode)
            m_Scene.UpdateView(Min, Avail.x, Avail.y);

            // Hover and click: a ray from the mouse against the bones' solid shapes. Matches the original
            // E23 example exactly: RAW mouse position (not pre-subtracted by Min), against a view whose
            // viewport is the panel's own ABSOLUTE screen rect (set in UpdateView above) - RayFromScreen
            // uses Viewport.Min/Max internally to find its own center, so it needs the SAME coordinate
            // space the mouse position is already in.
            const ImVec2 Mouse = ImGui::GetIO().MousePos;
            const bool bOrbiting = ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle);
            if (bHovered && !bOrbiting)
            {
                const auto Dir = m_Scene.m_View.RayFromScreen(Mouse.x, Mouse.y);
                float T = 0;
                int iHit = -1;
                PickWedge(*pSkeleton, m_Scaled, m_Scene.m_View.getPosition(), Dir, m_Scene.m_Radius, iHit, T, &m_PickHits);
                iHit = m_PickCycle.Next(m_PickHits, Mouse);      // (the mouse still since the last click: what is behind the bone picked then)
                m_iHovered = iHit;
                if (m_bJointsMode && m_JHandleHover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) StartHandleDrag(Mouse);   // a limit handle wins
                else if (m_bJointsMode && m_bPullHover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) StartPull();     // the handle wins over a pick
                else if (m_bJointsMode && m_bTwistHover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) StartTwist(Mouse);     // its twist ring
                else if (m_bJointsMode && m_bSwivelHover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) StartSwivel();       // the elbow/knee
                else if (m_bJointsMode && m_PinHover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_JointMsg = UnpinBone(m_PinHover);     // a pin's head: remove it
                else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    iHit = m_PickCycle.Click(m_PickHits, Mouse);
                    if (iHit != -1) Select(iHit, ImGui::GetIO().KeyCtrl, ImGui::GetIO().KeyShift);
                    else            ClearSelectionUnlessModifier(ImGui::GetIO().KeyCtrl, ImGui::GetIO().KeyShift);
                }
            }
            else if (!m_BoneTree.m_bTreeHovered) m_iHovered = -1;

            if (m_nBonesToFront > 0 && --m_nBonesToFront == 0) m_ShowPanel = "Bone Hierarchy";
            if (auto& Host = xresource_editor::g_ReferenceHost; !Host.m_At.empty() && Host.m_AtGuid.m_Instance == m_Document.m_Guid.m_Instance && UpdateJoints())
            {   // (opened from a part of a character in the Level view, "IK 2 6 12": the limbs, with its bones selected)
                std::istringstream In(std::exchange(Host.m_At, {})); std::string Mode; In >> Mode;
                if (Mode == "IK") { int First = -1, Last = -1; const int Was = std::exchange(m_EditMode, edit_ik_v); OnEditMode(Was, edit_ik_v); m_nBonesToFront = 5; m_Selected.clear();      // (the bones' IK menu is there: "Tail from here")
                    for (int b; In >> b; ) if (b >= 0 && b < int(m_JNames.size())) { if (m_Selected.empty()) First = b; Last = b; m_Selected.insert(b); }
                    // (a chain that points at the camera is a dot: seen from its side then, from whichever is nearer)
                    if (Last >= 0 && Last < int(m_WorldFrozen.size())) if (const auto D = m_WorldFrozen[std::size_t(Last)].m_Position - m_WorldFrozen[std::size_t(First)].m_Position; D.Length() > 1e-4f)
                    {
                        auto& Yaw = m_Scene.m_Angles.m_Yaw.m_Value; if (std::abs(D.m_X * std::sin(Yaw) + D.m_Z * std::cos(Yaw)) > 0.5f * D.Length())
                        { const float y = std::atan2(D.m_X, D.m_Z), a = std::remainder(y + 1.5707963f - Yaw, 6.2831853f), b = std::remainder(y - 1.5707963f - Yaw, 6.2831853f); Yaw += std::abs(b) < std::abs(a) - 1e-3f ? b : a; }
                    }
                }
            }
            if (m_bJointsMode != (m_EditMode != edit_bones_v)) m_EditMode = m_bJointsMode ? edit_constraints_v : edit_bones_v;      // (JointsView -On from the console: the bar follows)
            m_Settings.m_bTestJoints = m_bJointsMode;
            auto Style = m_Scene.Style();
            ResolveKinds(*pSkeleton, Desc());      // (each frame: a Kind just set shows without a compile)
            Style.m_Kinds = m_Kinds;
            if (m_EditMode == edit_ik_v || m_Settings.m_ColorMode == render_color_mode::IK_RENDER) { UpdateIKMap(); Style.m_Colors = m_IKColors; }      // (R197: the IK edit mode shows the limbs - never which tab is showing)
            Style.m_HideKinds = std::uint8_t((m_Settings.m_bHideRig ? 1u << int(resolved_kind::RIG) : 0u) | (m_Settings.m_bHideVirtual ? 1u << int(resolved_kind::VIRTUAL) : 0u));
            const int iLayer = m_Settings.m_ColorMode == render_color_mode::ACTIVE_LAYER_RENDER && !m_Settings.m_ActiveLayer.empty() ? pSkeleton->findMaskGroupIndex(xstrtool::CRC32(m_Settings.m_ActiveLayer)) : -1;
            BuildWedgeGeometry    (*pSkeleton, m_Scaled, m_IsTwist, Style, m_Selected, m_Scene.m_Radius, m_Settings.m_ColorMode, iLayer, m_iHovered, m_Outline);
            BuildWedgeFillGeometry(*pSkeleton, m_Scaled, m_IsTwist, Style, m_Selected, m_Scene.m_Radius, m_Settings.m_ColorMode, iLayer, m_iHovered, m_Fill);
            {   // the intents as the descriptor has them now (no compile needed to see a change)
                const auto nBones = pSkeleton->getBones().size();
                std::vector<std::uint8_t> Intents(nBones, 0), Suggested(nBones, 0);
                if (auto* pDesc = Desc())
                    for (std::size_t i = 0; i < nBones; ++i)
                    {
                        const auto  Raw = RawName(*pSkeleton, static_cast<int>(i));
                        const auto* pOv = FindBoneOverride(pDesc->m_RootBone, Raw);
                        const auto  Ov  = pOv ? pOv->m_Intent : xskeleton_desc::bone_intent::AUTO;
                        Intents[i]   = static_cast<std::uint8_t>(xskeleton_desc::ResolveIntent(Ov, Raw));
                        Suggested[i] = Ov == xskeleton_desc::bone_intent::AUTO;
                    }
                BuildIntentGlyphFills(m_Scaled, Intents, Suggested, Style, m_Selected, m_iHovered, m_Scene.m_Radius, m_Fill);
                BuildIntentGlyphs(m_Scaled, Intents, Suggested, Style, m_Selected, m_iHovered, m_Scene.m_Radius, m_Outline);
            }
            m_Scene.SetLines(m_Outline);
            m_Scene.SetFill(m_Fill);
            {   // the shadow fits the bones as they are drawn now: fitted to the rest bounds, a pose reaching past them lost its shadow (Tomas 2026-11-30, an arm raised)
                xmath::fvec3 Lo = m_Scene.m_Center, Hi = m_Scene.m_Center;
                for (const auto& W : m_Scaled) { const auto& P = W.m_Position; Lo = xmath::fvec3(std::min(Lo.m_X, P.m_X), std::min(Lo.m_Y, P.m_Y), std::min(Lo.m_Z, P.m_Z)); Hi = xmath::fvec3(std::max(Hi.m_X, P.m_X), std::max(Hi.m_Y, P.m_Y), std::max(Hi.m_Z, P.m_Z)); }
                m_ShadowCenter = (Lo + Hi) * 0.5f;
                m_ShadowRadius = std::max((Hi - Lo).Length() * 0.5f + m_Scene.m_Radius * 0.15f, m_Scene.m_Radius * 0.5f);      // (+ the flesh around the bones)
            }
            m_Scene.RenderShadow(*pWindow, &m_ShadowCenter, m_ShadowRadius);

            const bool bSkin = RenderSkinUnder(*pSkeleton, Min, Avail, Scale);      // (before the bones: they draw over it)
            xgpu::tools::imgui::AddCustomRenderCallback([this, bSkin](xgpu::cmd_buffer& CmdBuffer, const ImVec2&, const ImVec2&)
            {
                if (m_bOpen) m_Scene.DrawBones(CmdBuffer, !bSkin);      // (the skin's view drew the ground with its depth; ours again would cover the body - Tomas 2026-11-30)
            });
            if (!m_Scaled.empty())
            {   // the human scale reference: 1.8 m beside the skeleton as drawn (the PreTransform being edited), scaled with the view
                xmath::fvec3 BoxMin = m_Scaled[0].m_Position, BoxMax = BoxMin;
                for (const auto& W : m_Scaled) { BoxMin = BoxMin.Min(W.m_Position); BoxMax = BoxMax.Max(W.m_Position); }
                xeditor::scale_reference::FrameBeside(m_Scene.m_Distance, m_Scene.m_Target, m_Scene.m_View, Min, Avail, BoxMin, BoxMax, Scale);
                xeditor::scale_reference::DrawBesideBox(*ImGui::GetWindowDrawList(), m_Scene.m_View.getW2C(), m_Scene.m_View.getPosition(), Min, Avail, BoxMin, BoxMax, Scale);
            }
            m_Scene.DrawOverlay();

            RenderLabels(*pSkeleton, Min, Avail, Mouse);
            if (m_bJointsMode) DrawJointOverlay(Min, Avail, Scale, Mouse);
        }

        //----------------------------------------------------------------------------------------
        // Joints mode (J2, thin slice): the selected joint's allowed range drawn on the bone, a test pull (body_ik inside the limits) in a
        // sandbox pose that is never saved, and the Joints panel whose edits go through the Joint* commands only.
        //----------------------------------------------------------------------------------------

        int SelectedJoint() const noexcept { return m_Selected.size() == 1 ? *m_Selected.begin() : -1; }

        // the resolution, redone when the joint section or the skeleton changed
        bool UpdateJoints() noexcept
        {
            auto* pDesc = Desc(); auto* pSkeleton = Skeleton();
            if (!pDesc || !pSkeleton) return false;
            const auto Key = std::format("{}|{}", static_cast<const void*>(pSkeleton), xskeleton_joints::JointState(*pDesc));
            if (Key == m_JointKey) return !m_JNames.empty();
            m_JointKey = Key;
            if (!JointRig(m_JNames, m_JParents, m_JRest)) return false;
            m_JointRes = xskeleton_joints::Resolve(*pDesc, m_JNames, m_JParents, m_JRest);
            m_Ik.Setup(m_JParents, m_JointRes.m_Limits);
            if (m_bTestPose && m_TestPose.count() != m_JRest.count()) m_bTestPose = false;
            if (m_bPullHeld && !m_bPulling) m_bPullResolve = true;       // (the limits changed: the held pull is solved again next frame)
            return true;
        }

        // the sandbox pose replaces the frozen pose in the view (positions moved by their model-space change, axes turned)
        void ApplyJointPose(float Scale) noexcept
        {
            if (!UpdateJoints() || m_Scaled.size() != m_JNames.size()) return;
            std::vector<xmath::fquat> Rr; std::vector<xmath::fvec3> Pr;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_JRest, Rr, Pr);
            m_FrozenView.resize(m_Scaled.size());
            for (std::size_t i = 0; i < m_Scaled.size(); ++i) m_FrozenView[i] = m_Scaled[i].m_Position;
            m_RestR = Rr; m_RestP = Pr;
            if (!m_bTestPose) { m_CurR = Rr; m_CurP = Pr; return; }
            std::vector<xmath::fvec3> Pt;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_TestPose, m_CurR, Pt);
            m_CurP = Pt;
            for (std::size_t i = 0; i < m_Scaled.size(); ++i)
            {
                const auto D = (m_CurR[i] * Rr[i].ConjugateCopy()).NormalizeCopy();
                m_Scaled[i].m_Position = m_Scaled[i].m_Position + (Pt[i] - Pr[i]) * Scale;
                m_Scaled[i].m_Right = D * m_Scaled[i].m_Right;
                m_Scaled[i].m_Up    = D * m_Scaled[i].m_Up;
            }
        }

        bool ProjectView(const xmath::fvec3& P, const ImVec2& Min, const ImVec2& Size, ImVec2& Out) const noexcept
        {
            const xmath::fvec4 Clip = m_Scene.m_View.getW2C() * xmath::fvec4(P, 1.0f);
            if (Clip.m_W <= 1.0e-4f) return false;
            Out = ImVec2(Min.x + (Clip.m_X / Clip.m_W * 0.5f + 0.5f) * Size.x, Min.y + (Clip.m_Y / Clip.m_W * 0.5f + 0.5f) * Size.y);
            return true;
        }

        // the bone's chain child: the child with the most bones under it (a helper at the joint, such as Lilly's Ab_L_Forearm_Sub, is not
        // the limb - the pull grabbed it and moved the elbow, not the hand: Tomas 2026-11-28 "it was stuck")
        int FirstChild(int b) const noexcept
        {
            const int N = int(m_JParents.size());
            int Best = -1, BestN = -1;
            for (int c = b + 1; c < N; ++c)
            {
                if (m_JParents[c] != b) continue;
                int n = 0;
                for (int j = c + 1; j < N; ++j) for (int a = m_JParents[j]; a > b; a = m_JParents[a]) if (a == c) { ++n; break; }
                if (n > BestN) { Best = c; BestN = n; }
            }
            return Best;
        }

        void StartPull() noexcept
        {
            const int b = SelectedJoint();
            if (b < 0 || m_PullEff < 0) return;
            m_bPulling  = true;
            if (!m_bPullHeld) { m_PullBone = b; m_PullTwist = 0; m_bPullRot = false; m_bSwivel = false; }      // (a held pull keeps its chain and its twist: the joint selected now is the one being fixed, not the one pulled)
            // Include this pose: only that joint's limit is lifted, every other joint keeps its own
            if (m_bJInclude && m_JIncludeBone >= 0 && m_JIncludeBone < int(m_JointRes.m_Limits.size()))
            {
                auto Lim = m_JointRes.m_Limits;
                auto& J  = Lim[m_JIncludeBone];
                if (J.m_Type == xanimation::joint_type::HINGE && !m_bJIncludeBall) { J.m_HingeMin = -3.14159265f; J.m_HingeMax = 3.14159265f; }  // still a hinge: the pose explores its axis
                else J = xanimation::joint_limit{};                                                                                            // a ball (or "make it a ball"): free
                m_Ik.Setup(m_JParents, Lim);
            }
            else m_Ik.Setup(m_JParents, m_JointRes.m_Limits);
            m_PullPlane = m_PullTargetView = BeginPullBase(ViewScale());     // a pull solves from the pose it started on (and from its last result, kept only when as good: SolvePull)
        }

        // the twist ring's grab: a pull is held from the hand where it is (no move), then the ring turns it about the limb
        void StartTwist(const ImVec2& Mouse) noexcept
        {
            if (!m_bPullHeld) { StartPull(); m_bPulling = false; m_bPullHeld = true; }
            m_bTwisting = true; m_TwistLastA = std::atan2(Mouse.y - m_HandleScreen.y, Mouse.x - m_HandleScreen.x);
        }

        // pin a bone where it is in the pose shown (the test pose, else the rest): it holds while anything else is pulled
        std::string PinBone(int b, int Mode) noexcept
        {
            if (b < 0 || b >= int(m_JNames.size()) || m_JParents[b] < 0) return "Pin: pick a bone that is not the root";
            std::vector<xmath::fquat> R; std::vector<xmath::fvec3> P;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_bTestPose ? m_TestPose : m_JRest, R, P);
            std::erase_if(m_Pins, [&](const pull_pin& X) { return X.m_Bone == b; });
            m_Pins.push_back({ b, Mode, P[b], R[b] });
            m_bPullResolve = m_bPullHeld;
            static constexpr const char* M[] = { "", "position", "rotation", "position and rotation" };
            return std::format("{} pinned ({})", m_JNames[b], M[Mode & 3]);
        }
        // Feet planted = both feet pinned where they are (one mechanism: pins - R181); unticking takes the feet's pins away
        bool FeetPlanted(void) noexcept { const auto& F = PullFeet(); if (F.empty()) return false; for (const int f : F) if (std::none_of(m_Pins.begin(), m_Pins.end(), [&](const pull_pin& X) { return X.m_Bone == f; })) return false; return true; }
        std::string SetPlantFeet(bool bOn) noexcept
        {
            m_bPlantFeet = bOn;
            const auto Feet = PullFeet();
            if (Feet.empty()) return "Feet planted: no legs found (by name or shape)";
            for (const int f : Feet) { if (bOn) { if (std::none_of(m_Pins.begin(), m_Pins.end(), [&](const pull_pin& X) { return X.m_Bone == f; })) PinBone(f, 3); } else UnpinBone(f); }
            m_bPullResolve = m_bPullHeld;
            return bOn ? "Feet planted (both feet pinned)" : "Feet free";
        }
        std::string UnpinBone(int b) noexcept
        {
            const auto n = std::erase_if(m_Pins, [&](const pull_pin& X) { return b < 0 || X.m_Bone == b; });
            m_bPullResolve = m_bPullHeld;
            return n ? std::format("{} pin(s) removed", n) : std::string("no pin there");
        }

        // the pulled effector's rotation now (model space): the test pose when there is one, else the rest
        xmath::fquat PullEffRotation() const noexcept
        {
            if (m_PullEff < 0) return xmath::fquat::fromIdentity();
            std::vector<xmath::fquat> R; std::vector<xmath::fvec3> P;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_bTestPose && m_TestPose.count() == int(m_JParents.size()) ? m_TestPose : m_JRest, R, P);
            return m_PullEff < int(R.size()) ? R[std::size_t(m_PullEff)] : xmath::fquat::fromIdentity();
        }
        // the held test as a saved test pose (model space: the view's offsets turned back)
        // the held pull as one pose of a test (model space): false when nothing is pulled
        bool CapturePose(xskeleton_desc::pose_check_step& P) noexcept
        {
            if (!m_bPullHeld || m_PullBone < 0 || m_PullEff < 0 || m_PullEff >= int(m_FrozenView.size())) return false;
            const float S = std::max(ViewScale(), 1e-6f);
            std::vector<xmath::fquat> Rr; std::vector<xmath::fvec3> Pr;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_JRest, Rr, Pr);
            P.m_BoneName = m_JNames[std::size_t(m_PullBone)];
            // where the bone got to, not where the handle is (Tomas 2026-11-30: a handle dragged past the reach saved a point the test could never
            // reach): the pose saved is the pose you see, and a test fails only when something later breaks it
            std::vector<xmath::fquat> Rn; std::vector<xmath::fvec3> Pn;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_bTestPose ? m_TestPose : m_JRest, Rn, Pn);
            P.m_Target = Pn[std::size_t(m_PullEff)];
            P.m_Twist = m_PullTwist * 57.29578f; P.m_bSwivel = m_bSwivel;
            P.m_bRotate = m_bPullRot; P.m_Rotation = m_bPullRot ? Rn[std::size_t(m_PullEff)] : xmath::fquat::fromIdentity();     // (where it got to, as the position)
            P.m_Swivel = m_bSwivel ? Pn[std::size_t(m_PullBone)] : Pr[m_PullBone] + (m_SwivelTargetView - m_FrozenView[m_PullBone]) * (1.0f / S);
            return true;
        }
        // a new test: the feet and pins as they are now, and the held pull as its first pose
        bool CaptureCheck(xskeleton_desc::pose_check& C) noexcept
        {
            xskeleton_desc::pose_check_step P;
            if (!CapturePose(P)) return false;
            C.m_BoneName.clear(); C.m_Steps = { P };
            C.m_bPlantFeet = m_bPlantFeet; C.m_Pins.clear();
            for (const auto& Pn : m_Pins) C.m_Pins.push_back({ m_JNames[std::size_t(Pn.m_Bone)], Pn.m_Mode, Pn.m_P, Pn.m_R });
            return true;
        }
        // a saved test run as the held test: its poses in order, each reached point pinned (position) before the next; it stops at the first
        // pose that misses (Tomas 2026-11-30) - the held test is left on that pose. pRes: each pose's result. false when its bones are gone
        bool ApplyCheck(const xskeleton_desc::pose_check& C, check_result* pRes = nullptr) noexcept
        {
            auto BoneOf = [&](const std::string& Nm) { for (int i = 0; i < int(m_JNames.size()); ++i) if (m_JNames[std::size_t(i)] == Nm) return i; return -1; };
            const auto Poses = C.Poses();
            if (Poses.empty()) return false;
            for (const auto& P : Poses) { const int b = BoneOf(P.m_BoneName), e = b >= 0 ? FirstChild(b) : -1; if (e < 0 || e >= int(m_FrozenView.size())) return false; }
            const float S = ViewScale();
            std::vector<xmath::fquat> Rr; std::vector<xmath::fvec3> Pr;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_JRest, Rr, Pr);
            m_Pins.clear();
            for (const auto& P : C.m_Pins) if (const int pb = BoneOf(P.m_BoneName); pb >= 0) m_Pins.push_back({ pb, P.m_Mode, P.m_Position, P.m_Rotation });
            m_bPlantFeet = C.m_bPlantFeet; m_bTestPose = false;
            if (pRes) { pRes->m_Poses.clear(); pRes->m_bPass = true; }
            for (std::size_t k = 0; k < Poses.size(); ++k)
            {
                const auto& P = Poses[k];
                const int b = BoneOf(P.m_BoneName), e = FirstChild(b);
                m_PullBone = b; m_PullEff = e;
                m_Ik.Setup(m_JParents, m_JointRes.m_Limits);
                const xmath::fvec3 From = BeginPullBase(S);
                const xmath::fvec3 Goal = m_FrozenView[e] + (P.m_Target - Pr[e]) * S;
                m_PullTwist = P.m_Twist / 57.29578f; m_bPullRot = P.m_bRotate; m_PullRot = P.m_Rotation; m_bSwivel = P.m_bSwivel; m_SwivelTargetView = m_FrozenView[b] + (P.m_Swivel - Pr[b]) * S;
                // replayed as it was built - a drag: the target moves there in small steps, each solved from the last answer (one jump to a far
                // point with pins on can settle in a worse bend and miss a pose the person reached; Tomas 2026-11-30)
                constexpr int nSteps = 12;
                for (int i = 1; i <= nSteps; ++i) { m_PullPlane = m_PullTargetView = From + (Goal - From) * (float(i) / nSteps); SolvePull(S); }
                m_bPullHeld = true;
                const bool bOK = m_PullRep.m_Status == xanimation::ik_status::REACHED && m_PullNote.find("slid") == std::string::npos;
                std::string Note = m_PullNote; for (const auto& [j, F] : m_AtLimit) Note += std::format("; {} {}", m_JNames[std::size_t(j)], F);
                if (pRes) { pRes->m_Poses.push_back({ bOK, Note }); if (!bOK) { pRes->m_bPass = false; pRes->m_Note = std::format("pose {} ({}) missed: {}", k + 1, P.m_BoneName, Note); } }
                if (!bOK || k + 1 == Poses.size()) break;
                std::erase_if(m_Pins, [&](const pull_pin& X) { return X.m_Bone == e; });
                m_Pins.push_back({ e, P.m_bRotate ? 3 : 1, P.m_Target, P.m_Rotation });      // (reached: held there - its position, and its rotation when it asked one - while the next pose is solved)
            }
            if (pRes && pRes->m_bPass) pRes->m_Note = std::format("{} pose(s) reached; {}", Poses.size(), m_PullNote);
            return true;
        }
        // every saved test, run on the current limits; the user's held test is put back after
        void RunChecks() noexcept
        {
            auto* pDesc = Desc();
            m_CheckRes.clear(); m_bChecksStale = false;
            if (!pDesc || pDesc->m_PoseChecks.empty() || m_FrozenView.empty()) return;
            m_CheckJointState = xskeleton_joints::JointState(*pDesc);
            const auto Keep = std::make_tuple(m_PullBone, m_PullEff, m_PullTargetView, m_PullPlane, m_PullTwist, m_bPullRot, m_PullRot, m_bSwivel, m_SwivelTargetView, m_bPlantFeet, m_Pins, m_TestPose, m_bTestPose, m_bPullHeld, m_PullNote, m_PullRep, m_AtLimit, m_PullBase);
            for (const auto& C : pDesc->m_PoseChecks)
            {
                check_result Rz;
                if (C.Poses().empty()) Rz.m_Note = "no poses yet: pull a bone, then Add pose";
                else if (!ApplyCheck(C, &Rz)) { Rz = {}; Rz.m_Note = "its bones are gone"; }
                m_CheckRes.push_back(std::move(Rz));
            }
            std::tie(m_PullBone, m_PullEff, m_PullTargetView, m_PullPlane, m_PullTwist, m_bPullRot, m_PullRot, m_bSwivel, m_SwivelTargetView, m_bPlantFeet, m_Pins, m_TestPose, m_bTestPose, m_bPullHeld, m_PullNote, m_PullRep, m_AtLimit, m_PullBase) = Keep;
            m_Ik.Setup(m_JParents, m_JointRes.m_Limits);
        }
        std::string SaveCheck(std::string Name) noexcept
        {
            xskeleton_desc::pose_check C;
            const bool bPose = CaptureCheck(C);      // (nothing pulled: an empty test - Add pose fills it)
            if (!bPose) { C.m_bPlantFeet = m_bPlantFeet; for (const auto& Pn : m_Pins) C.m_Pins.push_back({ m_JNames[std::size_t(Pn.m_Bone)], Pn.m_Mode, Pn.m_P, Pn.m_R }); }
            if (Name.empty()) { auto* pD = Desc(); Name = std::format("Test {}", pD ? pD->m_PoseChecks.size() + 1 : 1); }
            C.m_Name = Name;
            const auto Err = CommitJointEdit("New test " + Name, [&](desc& D) { std::erase_if(D.m_PoseChecks, [&](const auto& X) { return X.m_Name == Name; }); D.m_PoseChecks.push_back(C); return std::string{}; });
            m_bChecksStale = true;
            if (!Err.empty()) return "New test: " + Err;
            return bPose ? "saved test " + Name + "; " + PinBone(m_PullEff, m_bPullRot ? 3 : 1) : "saved test " + Name + " (empty: pull a bone, then Add pose)";      // (the pose just added is pinned at once - its position - so the next pull holds it; Tomas 2026-11-30)
        }
        // a test's poses: Op 0 add (the held pull becomes its next pose), 1 save over pose k, 2 delete pose k (k from 1)
        std::string EditPose(std::string Name, int k, int Op) noexcept
        {
            xskeleton_desc::pose_check_step P;
            if (Op != 2 && !CapturePose(P)) return "Save pose: pull a bone first (the held pull is what is saved)";
            const auto Err = CommitJointEdit(std::format("{} pose of {}", Op == 0 ? "Add" : Op == 1 ? "Save" : "Delete", Name), [&](desc& D)
            {
                auto It = std::find_if(D.m_PoseChecks.begin(), D.m_PoseChecks.end(), [&](const auto& X) { return X.m_Name == Name; });
                if (It == D.m_PoseChecks.end()) return std::string("no test named ") + Name;
                if (It->m_Steps.empty() && !It->m_BoneName.empty()) { It->m_Steps = It->Poses(); It->m_BoneName.clear(); }      // (an old one-pose test: its pose becomes pose 1)
                if (Op == 0) { It->m_Steps.push_back(P); return std::string{}; }
                if (k < 1 || k > int(It->m_Steps.size())) return std::format("{} has no pose {}", Name, k);
                if (Op == 1) It->m_Steps[std::size_t(k - 1)] = P; else It->m_Steps.erase(It->m_Steps.begin() + (k - 1));
                return std::string{};
            });
            m_bChecksStale = true;
            if (Err.empty() && Op == 0) return std::format("{}: pose added; {}", Name, PinBone(m_PullEff, m_bPullRot ? 3 : 1));      // (added: pinned at once, its position; the user unpins it the usual way - Tomas 2026-11-30)
            return Err.empty() ? std::format("{}: pose {}", Name, Op == 1 ? "saved" : "deleted") : "Pose: " + Err;
        }
        std::string DeleteCheck(std::string Name) noexcept      // (a copy: the caller may pass the name of the test it erases - a dangling reference crashed the trashcan, Tomas 2026-11-30)
        {
            const auto Err = CommitJointEdit("Delete test pose " + Name, [&](desc& D) { return std::erase_if(D.m_PoseChecks, [&](const auto& X) { return X.m_Name == Name; }) ? std::string{} : std::string("no test pose named ") + Name; });
            m_bChecksStale = true;
            return Err.empty() ? "deleted test pose " + Name : "Delete test: " + Err;
        }

        // the elbow/knee handle's grab: a pull is held from the hand where it is, then the joint follows the mouse (a soft goal: the hand wins)
        void StartSwivel() noexcept
        {
            if (!m_bPullHeld) { StartPull(); m_bPulling = false; m_bPullHeld = true; }
            if (m_PullBone < 0 || m_PullBone >= int(m_Scaled.size())) return;
            if (!m_bSwivel) m_SwivelTargetView = m_Scaled[m_PullBone].m_Position;
            m_SwivelPlane = m_SwivelTargetView; m_bSwivel = m_bSwiveling = true;
        }

        // The pose a pull starts from: the test pose (else the rest) with the chain's joints that are outside their limits put on them - Lilly's
        // rest sat outside Tomas's edited upper-arm limit: the solve moved the arm onto it while the handle stayed at a hand the arm cannot
        // reach. A moved pose becomes the test pose (what is drawn); returns where the effector is in it (view space): the handle's start.
        xmath::fvec3 BeginPullBase(float S) noexcept
        {
            using namespace xanimation;
            m_PullBase = m_bTestPose ? m_TestPose : m_JRest;
            m_TestPose = m_PullBase;      // (a new pull's seed is where it starts: after Reset pose, the discarded pose seeded it and the answer depended on history)
            bool bMoved = false;
            std::vector<std::uint8_t> W; PullWritable(W);
            for (int a = 0; a < int(W.size()); ++a)     // (SolvePull's writable joints)
            {
                if (!W[a] || a >= int(m_JointRes.m_Limits.size()) || (m_bJInclude && a == m_JIncludeBone)) continue;    // (Include lifts that joint's limit)
                if (IsInside(m_JointRes.m_Limits[a], m_PullBase.m_Rotation[a])) continue;
                m_PullBase.m_Rotation[a] = ClampToLimit(m_JointRes.m_Limits[a], m_PullBase.m_Rotation[a]); bMoved = true;
            }
            if (bMoved) { m_TestPose = m_PullBase; m_bTestPose = true; }
            std::vector<xmath::fquat> R; std::vector<xmath::fvec3> Pr, Pb;
            details::WorldRP(skeleton_view{ m_JParents }, m_JRest, R, Pr);
            details::WorldRP(skeleton_view{ m_JParents }, m_PullBase, R, Pb);
            return m_FrozenView[m_PullEff] + (Pb[m_PullEff] - Pr[m_PullEff]) * S;
        }

        // The legs' feet and the hips (BodyRoles + FindWarpRig: by name, else by shape - what the compiler finds for foot IK); empty: no legs
        const std::vector<int>& PullFeet(void) noexcept
        {
            std::size_t Key = m_JNames.size() + 1;      // (the limbs change it: the cache follows an edit of LimbSetup / BodyBone / Limbs)
            if (const auto* pD = Desc()) { Key ^= std::hash<std::string>{}(pD->m_BodyBone) + std::size_t(pD->m_LimbSetup) * 31; for (const auto& L : pD->m_Limbs) Key = Key * 131 ^ std::hash<std::string>{}(L.m_Start + "|" + L.m_End) ^ std::size_t(L.m_Use); }
            if (m_FeetFor == Key) return m_FeetCache;
            m_FeetFor = Key; m_FeetCache.clear(); m_FeetHips = -1;
            const xanimation::skeleton_view SV{ m_JParents };
            std::vector<std::string_view> Names(m_JNames.begin(), m_JNames.end());
            const auto Rig = xskeleton_joints::ResolveBodyRig(Desc() ? *Desc() : xskeleton_desc::descriptor{}, SV, Names, m_JRest).m_Rig;
            if (!Rig.valid()) return m_FeetCache;
            m_FeetHips = Rig.m_Hips;
            for (const auto& L : Rig.m_Legs) if (L.m_Foot >= 0) m_FeetCache.push_back(L.m_Foot);
            return m_FeetCache;
        }

        // What a pull moves: the bone and two above it; with the feet planted, every bone from the pulled one down to the hips and each leg
        // (the root never)
        void PullWritable(std::vector<std::uint8_t>& W) noexcept
        {
            W.assign(m_JNames.size(), 0);
            auto Mark = [&](int a) { if (a >= 0 && a < int(W.size()) && m_JParents[a] >= 0) W[a] = 1; };
            if (!m_Pins.empty())
            {   // the whole body: the pulled bone down to the root, each pinned bone (the planted feet are pins) up to the hips
                PullFeet();
                for (int a = m_PullBone; a >= 0; a = m_JParents[a]) Mark(a);
                for (const auto& Pn : m_Pins) for (int a = Pn.m_Bone; a >= 0 && a != m_FeetHips; a = m_JParents[a]) Mark(a);
                Mark(m_FeetHips);
            }
            else for (int k = 0, a = m_PullBone; k < 3 && a >= 0; ++k, a = m_JParents[a]) Mark(a);
            for (int b = 0; b < int(W.size()); ++b) if (IKExcluded(b)) W[std::size_t(b)] = 0;      // R203: an excluded bone stays still
        }

        // The pull's request (the effector toward the held target) solved from the pose the pull started on; the same request again after
        // a limit edit (Test -> Adjust -> Retest: the user never re-creates the drag). Lists the chain's joints at a hard stop.
        void SolvePull(float Scale) noexcept
        {
            using namespace xanimation;
            if (m_PullEff < 0 || m_PullBone < 0 || m_PullEff >= int(m_FrozenView.size())) return;
            std::vector<xmath::fquat> Rr; std::vector<xmath::fvec3> Pr;
            details::WorldRP(skeleton_view{ m_JParents }, m_JRest, Rr, Pr);
            ik_task T; T.m_Bone = m_PullEff; T.m_bPosition = true;
            T.m_Position = Pr[m_PullEff] + (m_PullTargetView - m_FrozenView[m_PullEff]) * (1.0f / std::max(Scale, 1e-6f));
            std::vector<std::uint8_t> W; PullWritable(W);
            ik_task Tw; bool bTwist = false; xmath::fvec3 TwAx(1, 0, 0); xmath::fquat TwR0 = xmath::fquat::fromIdentity();
            if (std::abs(m_PullTwist) > 1e-4f && m_JParents[m_PullEff] >= 0)
            {   // the twist: the effector's start rotation turned about the limb (its parent bone's axis) - the effector joins the chain, its own limit
                // takes what it can and the rest flows up (forearm, upper arm twist)
                std::vector<xmath::fquat> Rb; std::vector<xmath::fvec3> Pb;
                details::WorldRP(skeleton_view{ m_JParents }, m_PullBase, Rb, Pb);
                const auto Ax = (Pb[m_PullEff] - Pb[m_JParents[m_PullEff]]).NormalizeSafeCopy();
                // a separate, soft rotation goal under a hard position: the hand stays where it is asked to be and the twist takes only what
                // the limits leave (one goal mixing both gave the position away for the rotation past the limits: the arm swung wildly -
                // a radian of rotation weighed as much as a body length of position)
                Tw.m_Bone = m_PullEff; Tw.m_bOrientation = true; Tw.m_Orientation = (details::AxisAngle(Ax, m_PullTwist) * Rb[m_PullEff]).NormalizeCopy();
                TwAx = Ax; TwR0 = Rb[m_PullEff];
                T.m_bHard = true; bTwist = true;
                W[m_PullEff] = 1;
            }
            if (m_bPullRot && m_JParents[m_PullEff] >= 0)
            {   // a full rotation (the gizmo's Rotate): the same soft goal under a hard position as the twist, toward any rotation
                Tw.m_Bone = m_PullEff; Tw.m_bOrientation = true; Tw.m_Orientation = m_PullRot;
                T.m_bHard = true; bTwist = true;
                W[m_PullEff] = 1;
            }
            std::vector<ik_task> Tk{ T }; body_ik_settings St;
            const int iTwist = bTwist ? 1 : -1;
            if (bTwist) Tk.push_back(Tw);
            for (const auto& Pn : m_Pins)
            {   // a pinned bone: hard, where it was pinned (the pulled bone's own pin gives way to the pull)
                if (Pn.m_Bone == m_PullEff || Pn.m_Bone < 0 || Pn.m_Bone >= int(W.size())) continue;
                ik_task P; P.m_Bone = Pn.m_Bone; P.m_bHard = true; P.m_bPosition = (Pn.m_Mode & 1) != 0; P.m_bOrientation = (Pn.m_Mode & 2) != 0;
                P.m_Position = Pn.m_P; P.m_Orientation = Pn.m_R; W[Pn.m_Bone] = 1; Tk.push_back(P);
                if (PullFeet().size() && m_FeetHips >= 0) St.m_TranslateBone = m_FeetHips;
            }
            int iSwivel = -1;
            if (m_bSwivel && m_PullBone >= 0 && m_JParents[m_PullBone] >= 0)
            {   // the swivel: the pulled bone's joint (elbow, knee) toward where it was dragged - soft and light, the hand's target wins
                ik_task E; E.m_Bone = m_PullBone; E.m_bPosition = true; E.m_Weight = 0.25f;
                E.m_Position = Pr[m_PullBone] + (m_SwivelTargetView - m_FrozenView[m_PullBone]) * (1.0f / std::max(Scale, 1e-6f));
                iSwivel = int(Tk.size()); Tk.push_back(E);
                Tk[0].m_bHard = true;      // (the hand is a pin while the elbow swings: the elbow moves only in what the hand leaves free - a real swivel)
            }
            std::vector<ik_task_report> Rep(Tk.size());
            if (!bTwist) m_Ik.SolveSeeded(m_PullBase, m_TestPose, W, Tk, Rep, m_TestPose, St);     // (from the start pose and the last result, the better kept: no jumps between equally good poses)
            else
            {   // the twist in steps of at most 45 deg from where the hand is now: a target near the opposite side gave the solver no direction
                // to turn (170 deg asked, nothing turned); each step starts from the last result, and it stops where the limits stop it
                auto TwistNow = [&](const xanimation::pose& P)
                {
                    std::vector<xmath::fquat> Rc; std::vector<xmath::fvec3> Pc;
                    details::WorldRP(skeleton_view{ m_JParents }, P, Rc, Pc);
                    const auto D = (Rc[m_PullEff] * TwR0.ConjugateCopy()).NormalizeCopy();
                    float a = 2.0f * std::atan2(xmath::fvec3(D.m_X, D.m_Y, D.m_Z).Dot(TwAx), D.m_W);
                    if (a > 3.14159265f) a -= 6.2831853f; else if (a < -3.14159265f) a += 6.2831853f;
                    return a;
                };
                const auto RotNow = [&](const xanimation::pose& P) { std::vector<xmath::fquat> Rc; std::vector<xmath::fvec3> Pc; details::WorldRP(skeleton_view{ m_JParents }, P, Rc, Pc); return Rc[m_PullEff]; };
                const auto Angle  = [](const xmath::fquat& A, const xmath::fquat& B) { return 2.0f * std::acos(std::min(1.0f, std::abs(xmath::fquat::Dot(A, B)))); };
                if (m_bPullRot)
                {   // the rotation in steps of at most 45 deg (as the twist): from where the bone is toward the rotation asked
                    auto Now = RotNow(m_TestPose.m_Rotation.size() == m_PullBase.m_Rotation.size() ? m_TestPose : m_PullBase);
                    for (int k = 0; k < 8; ++k)
                    {
                        const float a = Angle(Now, m_PullRot);
                        Tk[std::size_t(iTwist)].m_Orientation = xmath::fquat::Slerp(Now, m_PullRot, a > 0.785f ? 0.785f / a : 1.0f).NormalizeCopy();
                        m_Ik.SolveSeeded(m_PullBase, m_TestPose, W, Tk, Rep, m_TestPose, St);
                        const auto After = RotNow(m_TestPose);
                        const bool bDone = Angle(After, m_PullRot) < 0.0175f, bStuck = Angle(After, Now) < 0.0087f;
                        Now = After;
                        if (bDone || bStuck) break;
                    }
                    Rep[std::size_t(iTwist)].m_AngMiss = Angle(Now, m_PullRot);
                }
                else
                {
                float Now = TwistNow(m_TestPose.m_Rotation.size() == m_PullBase.m_Rotation.size() ? m_TestPose : m_PullBase);
                for (int k = 0; k < 8; ++k)
                {
                    const float Step = std::clamp(m_PullTwist - Now, -0.785f, 0.785f);
                    Tk[std::size_t(iTwist)].m_Orientation = (details::AxisAngle(TwAx, Now + Step) * TwR0).NormalizeCopy();
                    m_Ik.SolveSeeded(m_PullBase, m_TestPose, W, Tk, Rep, m_TestPose, St);
                    const float After = TwistNow(m_TestPose);
                    const bool bDone = std::abs(m_PullTwist - After) < 0.0175f, bStuck = std::abs(After - Now) < 0.0087f;
                    Now = After;
                    if (bDone || bStuck) break;
                }
                Rep[std::size_t(iTwist)].m_AngMiss = std::abs(m_PullTwist - Now);      // (against the twist asked, not the last step)
                }
            }
            m_PullRep = Rep[0];
            m_bTestPose = true;
            m_PullNote = m_PullRep.m_Status == ik_status::REACHED ? std::string("Target reached") : std::format("Target not reached - {:.1f} cm short ({})", m_PullRep.m_PosMiss * 100.0f, PullReason(m_PullRep, W));
            if (bTwist && m_bPullRot) m_PullNote += Rep[1].m_AngMiss < 0.0175f ? std::string("; rotation reached") : std::format("; rotation {:.0f} deg short (the limits stop it)", Rep[1].m_AngMiss * 57.29578f);
            else if (bTwist) m_PullNote += Rep[1].m_AngMiss < 0.0175f ? std::format("; twist {:.0f} deg", m_PullTwist * 57.29578f) : std::format("; twist {:.0f} deg, {:.0f} deg short (the limits stop it)", m_PullTwist * 57.29578f, Rep[1].m_AngMiss * 57.29578f);
            if (iSwivel >= 0)
            {   // how far the elbow/knee actually swung (it moves on a circle about the limb's line; the limits may stop it)
                std::vector<xmath::fquat> Ra; std::vector<xmath::fvec3> Pa, Pb0;
                details::WorldRP(skeleton_view{ m_JParents }, m_TestPose, Ra, Pa);
                details::WorldRP(skeleton_view{ m_JParents }, m_PullBase, Ra, Pb0);
                const float Moved = (Pa[m_PullBone] - Pb0[m_PullBone]).Length(), Miss = Rep[std::size_t(iSwivel)].m_PosMiss;
                m_PullNote += Miss < 0.01f ? std::format("; elbow/knee swung {:.1f} cm, where asked", Moved * 100.0f)
                                           : std::format("; elbow/knee swung {:.1f} cm ({:.1f} cm from the mouse: it moves on a circle about the limb; the stops below say if a limit holds it)", Moved * 100.0f, Miss * 100.0f);
            }
            if (Rep.size() > std::size_t(1 + (iSwivel >= 0) + (iTwist >= 0)))
            {
                float Slide = 0; for (std::size_t i = 1; i < Rep.size(); ++i) if (int(i) != iSwivel && int(i) != iTwist) Slide = std::max(Slide, Rep[i].m_PosMiss);
                m_PullNote += Slide < 0.002f ? std::string(FeetPlanted() && m_Pins.size() == PullFeet().size() ? "; feet held" : "; pins held") : std::format("; a pin slid {:.1f} cm", Slide * 100.0f);
            }
            m_AtLimit.clear();
            for (int j = int(W.size()) - 1; j >= 0; --j)
            {
                if (!W[j] || j >= int(m_JointRes.m_Limits.size())) continue;
                const auto E = Evaluate(m_JointRes.m_Limits[j], m_TestPose.m_Rotation[j], 2e-3f);
                if (!E.m_Faces) continue;
                m_AtLimit.push_back({ j, (E.m_Faces & joint_face::HINGE_HIGH) ? "hinge upper stop" : (E.m_Faces & joint_face::HINGE_LOW) ? "hinge lower stop"
                                       : (E.m_Faces & joint_face::SWING) ? "swing at hard stop" : (E.m_Faces & joint_face::TWIST) ? "twist at hard stop" : "at a hard stop" });
            }
        }

        // why a pull stopped short, in words
        std::string PullReason(const xanimation::ik_task_report& R, const std::vector<std::uint8_t>& W) const
        {
            using namespace xanimation;
            if (R.m_Status == ik_status::REACHED) return "reached";
            if (R.m_Reasons & ik_reason::LIMIT)
            {
                std::string S;      // every joint of the chain that is on a limit, nearest the end first
                for (int b = int(W.size()) - 1; b >= 0; --b)
                {
                    if (!W[b]) continue;
                    const auto E = Evaluate(m_JointRes.m_Limits[b], m_TestPose.m_Rotation[b], 2e-3f);
                    if (!E.m_Faces) continue;
                    const char* pFace = (E.m_Faces & joint_face::HINGE_HIGH) ? "hinge upper limit" : (E.m_Faces & joint_face::HINGE_LOW) ? "hinge lower limit"
                                      : (E.m_Faces & joint_face::SWING) ? "swing limit" : (E.m_Faces & joint_face::TWIST) ? "twist limit" : "limit";
                    S += std::format("{}{} at its {}", S.empty() ? "" : ", ", m_JNames[b], pFace);
                }
                if (S.empty()) S = "a joint limit";
                if (R.m_Reasons & ik_reason::REACH) S += "; also beyond reach of the chain";      // (both: a straight arm pulled along itself)
                return S;
            }
            if (R.m_Reasons & ik_reason::REACH)  return "beyond reach of the chain";
            if (R.m_Reasons & ik_reason::LOCKED) return !m_Pins.empty() ? "the pins (planted feet included) hold the body" : "the chain is 3 bones: the rest of the body is held";
            if (R.m_Reasons & ik_reason::BUDGET) return "the solver ran out of iterations";
            return "missed";
        }

        //----------------------------------------------------------------------------------------
        // J3: the limit's own handles (drag the cone's edges and centre, the twist and hinge arcs' ends), Include this pose, the joint
        // frame, the guided check, display filters. Every edit is one JointSet (one undo step, console parity); Esc cancels a drag.
        //----------------------------------------------------------------------------------------
        enum jh : int { JH_RY_P, JH_RY_N, JH_RZ_P, JH_RZ_N, JH_CENTRE, JH_TW_LO, JH_TW_HI, JH_H_MIN, JH_H_MAX, JH_RELAX, JH_ROLL, JH_COUNT };
        static const char* JHName(int k) noexcept
        {
            static constexpr const char* N[] = { "swing y radius", "swing y radius", "swing z radius", "swing z radius", "swing centre", "twist low end", "twist high end", "hinge min", "hinge max", "relaxed pose" , "rotate the cone about its centre" };
            static_assert(sizeof(N) / sizeof(N[0]) == JH_COUNT, "one name per handle");
            return k >= 0 && k < JH_COUNT ? N[k] : "?";
        }
        static const char* JHTag(int k) noexcept
        {
            static constexpr const char* N[] = { "RY+", "RY-", "RZ+", "RZ-", "C", "TW-", "TW+", "H-", "H+", "RX", "ROT" };
            static_assert(sizeof(N) / sizeof(N[0]) == JH_COUNT, "one tag per handle");
            return k >= 0 && k < JH_COUNT ? N[k] : "?";
        }

        struct joint_draw_ctx { xmath::fvec3 P0, C, Dir, Ref; xmath::fquat Ap = xmath::fquat::fromIdentity(), Frame = xmath::fquat::fromIdentity(); float Len = 0, Twist = 0; };

        joint_draw_ctx JointCtx(int b, const xanimation::joint_limit& L, const xmath::fquat& Local) const noexcept
        {
            using namespace xanimation;
            joint_draw_ctx K;
            const int c = FirstChild(b);
            K.P0  = m_Scaled[b].m_Position;
            K.Len = std::max(c >= 0 ? (m_Scaled[c].m_Position - K.P0).Length() : 0.0f, 0.03f * m_Scene.m_Radius);
            const auto ParentR = m_JParents[b] >= 0 ? m_CurR[m_JParents[b]] : xmath::fquat::fromIdentity();
            K.Ap = (ParentR * L.m_Rest * L.m_Frame).NormalizeCopy(); K.Frame = L.m_Frame;
            float Sy = 0, Sz = 0, T = 0; bool Sing = false;
            if (L.m_Type == joint_type::BALL) details::SplitBall(JointRotation(L, Local), Sy, Sz, T, Sing);
            const auto Sw = K.Ap * details::ExpV(xmath::fvec3(0, Sy, Sz));
            K.Dir = Sw * xmath::fvec3(1, 0, 0); K.Ref = Sw * xmath::fvec3(0, 1, 0); K.C = K.P0 + K.Dir * (K.Len * 0.6f); K.Twist = T;
            return K;
        }
        static xmath::fvec3 ConePoint(const joint_draw_ctx& K, float Sy, float Sz) noexcept { return K.P0 + (K.Ap * (xanimation::details::MakeBall(Sy, Sz, 0) * xmath::fvec3(1, 0, 0))) * (K.Len * 0.9f); }
        static xmath::fvec3 TwistPoint(const joint_draw_ctx& K, float a, float r = 0.18f) noexcept { return K.C + (xanimation::details::AxisAngle(K.Dir, a) * K.Ref) * (K.Len * r); }
        static xmath::fvec3 HingePoint(const joint_draw_ctx& K, float a) noexcept { return K.P0 + (K.Ap * (xanimation::details::AxisAngle(xmath::fvec3(0, 0, 1), a) * xmath::fvec3(1, 0, 0))) * (K.Len * 0.9f); }

        static float RollRing(const xanimation::joint_limit& L) noexcept { return 0.3f * std::min(L.m_SwingRy, L.m_SwingRz); }      // the rotate ring's radius around the centre (swing radians)
        static bool HandleUsed(const xanimation::joint_limit& L, int k) noexcept
        {
            using namespace xanimation;
            if (L.m_Type == joint_type::HINGE) return k == JH_H_MIN || k == JH_H_MAX;
            if (L.m_Type != joint_type::BALL) return false;
            if (k == JH_RELAX) return true;      // (the relaxed arrow's head: drag it around the joint)
            if (k == JH_RY_P || k == JH_RY_N) return L.m_SwingY == axis_motion::LIMITED;
            if (k == JH_RZ_P || k == JH_RZ_N) return L.m_SwingZ == axis_motion::LIMITED;
            if (k == JH_CENTRE) return L.m_SwingY != axis_motion::FREE || L.m_SwingZ != axis_motion::FREE;
            if (k == JH_ROLL)   return L.m_SwingY == axis_motion::LIMITED && L.m_SwingZ == axis_motion::LIMITED;      // (an ellipse to turn)
            if (k == JH_TW_LO || k == JH_TW_HI) return L.m_Twist == axis_motion::LIMITED && L.m_TwistHalf < 3.14f;
            return false;
        }
        static xmath::fvec3 HandlePoint(const joint_draw_ctx& K, const xanimation::joint_limit& L, int k) noexcept
        {
            switch (k)
            {
            case JH_RY_P:   return ConePoint(K, L.m_SwingCy + L.m_SwingRy, L.m_SwingCz);
            case JH_RY_N:   return ConePoint(K, L.m_SwingCy - L.m_SwingRy, L.m_SwingCz);
            case JH_RZ_P:   return ConePoint(K, L.m_SwingCy, L.m_SwingCz + L.m_SwingRz);
            case JH_RZ_N:   return ConePoint(K, L.m_SwingCy, L.m_SwingCz - L.m_SwingRz);
            case JH_CENTRE: return ConePoint(K, L.m_SwingCy, L.m_SwingCz);
            case JH_TW_LO:  return TwistPoint(K, L.m_TwistCentre - L.m_TwistHalf, 0.39f);      // (on the twist disk, between its inner and outer edge)
            case JH_TW_HI:  return TwistPoint(K, L.m_TwistCentre + L.m_TwistHalf, 0.39f);
            case JH_H_MIN:  return HingePoint(K, L.m_HingeMin);
            case JH_RELAX:  return K.P0 + ((K.Ap * L.m_Relaxed) * xmath::fvec3(1, 0, 0)) * (K.Len * 1.15f);      // the relaxed arrow's tip
            case JH_ROLL:   { auto Kl = K; Kl.Ap = (K.Ap * K.Frame.ConjugateCopy() * L.m_Frame).NormalizeCopy(); return ConePoint(Kl, L.m_SwingCy + RollRing(L), L.m_SwingCz); }
            default:        return HingePoint(K, L.m_HingeMax);
            }
        }
        // a handle's parameters (radians, or a scale of both radii with Shift)
        static int HandleParams(const xanimation::joint_limit& L, int k, bool bBoth, float p[2]) noexcept
        {
            switch (k)
            {
            case JH_RY_P: case JH_RY_N: p[0] = bBoth ? 1.0f : L.m_SwingRy; return 1;
            case JH_RZ_P: case JH_RZ_N: p[0] = bBoth ? 1.0f : L.m_SwingRz; return 1;
            case JH_CENTRE: p[0] = L.m_SwingCy; p[1] = L.m_SwingCz; return 2;
            case JH_TW_LO:  p[0] = L.m_TwistCentre - L.m_TwistHalf; return 1;
            case JH_TW_HI:  p[0] = L.m_TwistCentre + L.m_TwistHalf; return 1;
            case JH_H_MIN:  p[0] = L.m_HingeMin; return 1;
            case JH_RELAX:  { float T; bool bS; xanimation::details::SplitBall(L.m_Relaxed, p[0], p[1], T, bS); return 2; }
            case JH_ROLL:   p[0] = 0; return 1;      // (the turn from the drag's start)     // (its swing; the relaxed twist stays)
            default:        p[0] = L.m_HingeMax; return 1;
            }
        }
        static xanimation::joint_limit WithParams(const xanimation::joint_limit& L0, int k, bool bBoth, const float p[2]) noexcept
        {
            constexpr float Pi = 3.14159265f, MinR = 0.5f * Pi / 180.0f, MaxR = 179.0f * Pi / 180.0f;
            auto L = L0;
            switch (k)
            {
            case JH_RY_P: case JH_RY_N: case JH_RZ_P: case JH_RZ_N:
                if (bBoth) { const float s = std::max(p[0], 0.01f); L.m_SwingRy = std::clamp(L0.m_SwingRy * s, MinR, MaxR); L.m_SwingRz = std::clamp(L0.m_SwingRz * s, MinR, MaxR); }
                else if (k <= JH_RY_N) L.m_SwingRy = std::clamp(p[0], MinR, MaxR);
                else                   L.m_SwingRz = std::clamp(p[0], MinR, MaxR);
                break;
            case JH_CENTRE: L.m_SwingCy = std::clamp(p[0], -Pi * 0.9f, Pi * 0.9f); L.m_SwingCz = std::clamp(p[1], -Pi * 0.9f, Pi * 0.9f); break;
            case JH_TW_LO: case JH_TW_HI:
            {
                float Lo = L0.m_TwistCentre - L0.m_TwistHalf, Hi = L0.m_TwistCentre + L0.m_TwistHalf;
                if (k == JH_TW_LO) Lo = std::min(p[0], Hi); else Hi = std::max(p[0], Lo);
                L.m_TwistCentre = 0.5f * (Lo + Hi); L.m_TwistHalf = std::min(Pi, 0.5f * (Hi - Lo));
                break;
            }
            case JH_H_MIN: L.m_HingeMin = std::clamp(p[0], -Pi, L0.m_HingeMax); break;
            case JH_ROLL:
            {
                const float a = std::clamp(p[0], -Pi, Pi), c = std::cos(a), sn = std::sin(a);
                const auto Rx = xanimation::details::AxisAngle(xmath::fvec3(1, 0, 0), a);
                L.m_Frame = (L0.m_Frame * Rx).NormalizeCopy();
                L.m_SwingCy = L0.m_SwingCy * c + L0.m_SwingCz * sn; L.m_SwingCz = -L0.m_SwingCy * sn + L0.m_SwingCz * c;
                L.m_Relaxed = (Rx.ConjugateCopy() * L0.m_Relaxed * Rx).NormalizeCopy();
                break;
            }
            case JH_RELAX: { float Sy, Sz, T; bool bS; xanimation::details::SplitBall(L0.m_Relaxed, Sy, Sz, T, bS); L.m_Relaxed = xanimation::details::MakeBall(std::clamp(p[0], -Pi * 0.95f, Pi * 0.95f), std::clamp(p[1], -Pi * 0.95f, Pi * 0.95f), T); break; }
            default:       L.m_HingeMax = std::clamp(p[0], L0.m_HingeMin, Pi); break;
            }
            return L;
        }

        void StartHandleDrag(const ImVec2& Mouse) noexcept
        {
            const int b = SelectedJoint();
            if (b < 0 || m_JHandleHover < 0 || b >= int(m_JointRes.m_Limits.size())) return;
            for (const auto& H : m_JHandles) if (H.m_Kind == m_JHandleHover) m_JDragHandle0 = H.m_Screen;
            m_JDrag = m_JHandleHover; m_JDragShift = ImGui::GetIO().KeyShift;
            m_JDragStart = m_JPreview = m_JointRes.m_Limits[b];
            m_JDragMouse0 = Mouse;
        }

        // the handle follows the mouse: its parameters solved so the handle's screen point lands under the mouse (Gauss-Newton from the drag's start)
        void DragHandle(const joint_draw_ctx& K, const ImVec2& Min, const ImVec2& Size, const ImVec2& Mouse) noexcept
        {
            const bool bBoth = m_JDragShift && m_JDrag <= JH_RZ_N;
            float p[2] = {}, h0[2] = {};
            const int n = HandleParams(m_JDragStart, m_JDrag, bBoth, p);
            h0[0] = p[0]; h0[1] = p[1];
            const ImVec2 Target(m_JDragHandle0.x + Mouse.x - m_JDragMouse0.x, m_JDragHandle0.y + Mouse.y - m_JDragMouse0.y);
            auto Screen = [&](const float q[2], ImVec2& S) { return ProjectView(HandlePoint(K, WithParams(m_JDragStart, m_JDrag, bBoth, q), m_JDrag), Min, Size, S); };
            if (m_JDrag == JH_ROLL)
            {
                constexpr float TwoPi = 6.2831853f;
                auto Wrap = [&](float d) { while (d > 3.14159265f) d -= TwoPi; while (d < -3.14159265f) d += TwoPi; return d; };
                ImVec2 Cs, K0, K1;
                if (ProjectView(HandlePoint(K, m_JDragStart, JH_CENTRE), Min, Size, Cs))
                {
                    auto Ang = [&](const ImVec2& P) { return std::atan2(P.y - Cs.y, P.x - Cs.x); };
                    const float q0[2] = { 0, 0 }, q1[2] = { 0.05f, 0 };
                    const float Sign = Screen(q0, K0) && Screen(q1, K1) && Wrap(Ang(K1) - Ang(K0)) < 0 ? -1.0f : 1.0f;
                    p[0] = Wrap(Ang(Mouse) - Ang(m_JDragMouse0)) * Sign;
                }
            }
            for (int It = 0; It < 8 && m_JDrag != JH_ROLL; ++It)
            {
                ImVec2 S; if (!Screen(p, S)) break;
                const float ex = Target.x - S.x, ey = Target.y - S.y;
                if (ex * ex + ey * ey < 0.25f) break;
                float J[2][2] = {};
                for (int d = 0; d < n; ++d)
                {
                    float q[2] = { p[0], p[1] }; constexpr float h = 1e-3f; q[d] += h;
                    ImVec2 S2; if (!Screen(q, S2)) return;
                    J[0][d] = (S2.x - S.x) / h; J[1][d] = (S2.y - S.y) / h;
                }
                if (n == 1)
                {
                    const float jj = J[0][0] * J[0][0] + J[1][0] * J[1][0];
                    if (jj < 1e-6f) break;
                    p[0] += (J[0][0] * ex + J[1][0] * ey) / (jj + 1.0f);
                }
                else
                {
                    const float a = J[0][0], bb = J[0][1], c = J[1][0], d = J[1][1];
                    const float A11 = a * a + c * c + 1.0f, A12 = a * bb + c * d, A22 = bb * bb + d * d + 1.0f, g1 = a * ex + c * ey, g2 = bb * ex + d * ey;
                    const float Det = A11 * A22 - A12 * A12;
                    if (std::abs(Det) < 1e-9f) break;
                    p[0] += (A22 * g1 - A12 * g2) / Det; p[1] += (A11 * g2 - A12 * g1) / Det;
                }
                if (!bBoth) HandleParams(WithParams(m_JDragStart, m_JDrag, false, p), m_JDrag, false, p);     // keep inside the clamps
            }
            m_JPreview = WithParams(m_JDragStart, m_JDrag, bBoth, p);
            float q0[2], q1[2];
            HandleParams(m_JDragStart, m_JDrag, false, q0); HandleParams(m_JPreview, m_JDrag, false, q1);
            constexpr float D = 57.29578f;
            m_JDragTip = n == 2 ? std::format("{}: {:.1f}, {:.1f} deg (delta {:+.1f}, {:+.1f})", JHName(m_JDrag), q1[0] * D, q1[1] * D, (q1[0] - q0[0]) * D, (q1[1] - q0[1]) * D)
                       : bBoth ? std::format("both swing radii: {:.1f}, {:.1f} deg (x{:.2f})", m_JPreview.m_SwingRy * D, m_JPreview.m_SwingRz * D, p[0])
                       : std::format("{}: {:.1f} deg (delta {:+.1f})", JHName(m_JDrag), q1[0] * D, (q1[0] - q0[0]) * D);
            (void)h0;
        }

        // the JointSet arguments that reproduce a limit's ranges (degrees)
        static std::string JointSetArgs(const xanimation::joint_limit& L)
        {
            constexpr float D = 57.29578f;
            using namespace xanimation;
            if (L.m_Type == joint_type::HINGE) return std::format("-Geometry Hinge -Hinge \"{} {}\"", L.m_HingeMin * D, L.m_HingeMax * D);
            if (L.m_Type == joint_type::BALL)
            {
                static constexpr const char* Ax[] = { "Free", "Limited", "Locked" };
                const auto Rx = xskeleton_joints::RelaxedAngles(L.m_Type, L.m_Relaxed);
                return std::format("-Geometry Ball -Swing \"{} {} {} {}\" -Twist \"{} {}\" -Axes \"{} {} {}\" -Relaxed \"{} {} {}\"", L.m_SwingCy * D, L.m_SwingCz * D, L.m_SwingRy * D, L.m_SwingRz * D
                                  , L.m_TwistCentre * D, L.m_TwistHalf * D, Ax[int(L.m_SwingY)], Ax[int(L.m_SwingZ)], Ax[int(L.m_Twist)], Rx.m_X, Rx.m_Y, Rx.m_Z);
            }
            return L.m_Type == joint_type::FIXED ? "-Geometry Fixed" : "-Geometry Free";
        }

        // one JointSet for the joint (with its mirror when symmetry is on); a reviewed, different other side asks first
        std::string CommitJointLimit(const std::string& Name, const std::string& Args, bool bSym) noexcept
        {
            const auto R = JointCommand(std::format("JointSet -Bone {} {}{}", xeditor::Quote(Name), Args, bSym ? " -Mirror 1" : ""));
            if (R.find("asymmetric pair") != std::string::npos)
            {
                m_bJAsymPopup = true; m_JAsymMsg = R;
                m_JAsymName = std::format("JointSet -Bone {} {} -Mirror 1 -Force 1", xeditor::Quote(Name), Args);       // overwrite the other side
                m_JAsymArgs = std::format("JointSet -Bone {} {}", xeditor::Quote(Name), Args);                          // this side only
            }
            return R;
        }
        std::string MirrorJoint(const std::string& Name) noexcept
        {
            const auto R = JointCommand(std::format("JointMirror -Bone {}", xeditor::Quote(Name)));
            if (R.find("asymmetric pair") != std::string::npos)
            { m_bJAsymPopup = true; m_JAsymMsg = R; m_JAsymName = std::format("JointMirror -Bone {} -Force 1", xeditor::Quote(Name)); m_JAsymArgs.clear(); }
            return R;
        }
        // the asymmetric pair's choice: 0 overwrite the other side, 1 this side only, 2 cancel (the commands were kept when it was asked)
        std::string ResolveAsym(int Choice) noexcept
        {
            std::string R = "cancelled: nothing changed";
            if (Choice == 0) R = JointCommand(m_JAsymName);
            if (Choice == 1 && !m_JAsymArgs.empty()) R = JointCommand(m_JAsymArgs);
            m_bJAsymPopup = false; m_JAsymMsg.clear(); m_JointMsg = R;
            return R;
        }

        // the mirror of a limit on the other side's bone (what a symmetric edit will give it), for its ghost
        bool MirrorPreview(int Src, const xanimation::joint_limit& L, int& Dst, xanimation::joint_limit& Out) const
        {
            std::vector<std::string_view> Views(m_JNames.begin(), m_JNames.end());
            Dst = xanimation::FindMirrorBone(Views, Src);
            if (Dst < 0 || Dst == Src) return false;
            const int N = int(m_JNames.size());
            std::vector<xmath::fquat> W(N);
            for (int i = 0; i < N; ++i) W[i] = m_JParents[i] < 0 ? m_JRest.m_Rotation[i] : W[m_JParents[i]] * m_JRest.m_Rotation[i];
            const float Fd = xanimation::MeasureFacingDeg(xanimation::skeleton_view{ m_JParents }, Views, m_JRest) * xskeleton_joints::deg_v;
            Out = xanimation::Mirror(L, W[Src], W[Dst], m_JRest.m_Rotation[Dst], xmath::fvec3(std::cos(Fd), 0, -std::sin(Fd)));
            return true;
        }

        // the joints needing attention: a frame to confirm, a review to redo, outside its limit in the pose shown, an error
        struct joint_attention { int m_Bone; std::string m_Why; bool m_bFrame; };
        std::vector<joint_attention> JointAttention() const
        {
            std::vector<joint_attention> A;
            auto* pDesc = const_cast<session*>(this)->Desc();
            for (int b = 0; b < int(m_JNames.size()); ++b)
            {
                if (m_JointRes.m_Source[b].find("frame needs confirmation") != std::string::npos) A.push_back({ b, "frame to confirm", true });
                if (pDesc) if (const auto* pO = pDesc->findJointOverride(m_JNames[b]); pO && pO->m_Review == xskeleton_desc::joint_review::NEEDS_REVIEW) A.push_back({ b, "changed since its review", false });
                if (m_bTestPose && b < m_TestPose.count() && !xanimation::Evaluate(m_JointRes.m_Limits[b], m_TestPose.m_Rotation[b], 2e-3f).m_bInside) A.push_back({ b, "outside its limit in this pose", false });
            }
            return A;
        }

        // a frame change: the new frame (bone frame) of the selected joint, rotating the envelope with it or keeping it where it is
        std::string ApplyFrame(bool bKeepEnvelope, bool bSym) noexcept
        {
            const int b = m_JFrameBone;
            if (b < 0 || b >= int(m_JNames.size())) return "no frame change pending";
            const auto& L = m_JointRes.m_Limits[b];
            const auto& F = m_JFrameNew;
            std::string Args = std::format("-Frame \"{} {} {} {}\"", F.m_X, F.m_Y, F.m_Z, F.m_W);
            if (bKeepEnvelope && (L.m_Type == xanimation::joint_type::BALL || L.m_Type == xanimation::joint_type::HINGE))
            {
                auto Keep = xanimation::FitFromSamples(L.m_Type, L.m_Rest, F, xanimation::LimitBoundarySamples(L), 0.0f);
                Keep.m_SwingY = L.m_SwingY; Keep.m_SwingZ = L.m_SwingZ; Keep.m_Twist = L.m_Twist;
                Args += " " + JointSetArgs(Keep);
            }
            m_bJFramePending = false; m_JFrameRoll = 0;
            return CommitJointLimit(m_JNames[b], Args, bSym);
        }
        //----------------------------------------------------------------------------------------
        // J4 Analyze clips: the packages' evidence (JointEvidence.bin written by their compile), a widen-only proposal per joint, applied
        // only by the user, as one undo step, and refused when the joints or the skeleton changed since the analysis.
        //----------------------------------------------------------------------------------------
        std::string FitStateKey() noexcept
        {
            auto* pDesc = Desc();
            std::string K = pDesc ? xskeleton_joints::JointState(*pDesc) : std::string{};
            for (const auto& N : m_JNames) { K += '|'; K += N; }
            return K;
        }

        // every package compiled against this skeleton: the AnimPackage logs next to this skeleton's log folder
        void FitLoadSources() noexcept
        {
            m_FitSources.clear();
            if (!UpdateJoints()) return;
            const std::filesystem::path LogsRoot = std::filesystem::path(m_Document.m_LogPath).parent_path().parent_path().parent_path().parent_path();
            const std::uint64_t Me = m_Document.m_Guid.m_Instance.m_Value;
            std::error_code Ec;
            for (std::filesystem::recursive_directory_iterator It(LogsRoot / L"AnimPackage", Ec), End; !Ec && It != End; It.increment(Ec))
            {
                if (It->path().filename() != L"JointEvidence.bin") continue;
                jfit_source S;
                S.m_Path = It->path().wstring();
                if (!xskeleton_joint_evidence::Read(S.m_Path, S.m_E) || S.m_E.m_Skeleton != Me) continue;
                S.m_Package = xstrtool::To(It->path().parent_path().stem().wstring());
                S.m_bStale = S.m_E.m_Bones != m_JNames;            // the skeleton's bones changed since that package compiled
                S.m_bUse = !S.m_bStale;
                if (m_bFitUseList) { const auto& Picks = m_CProps.m_FromAnims.m_Animations; if (std::none_of(Picks.begin(), Picks.end(), [&](const auto& P) { return S.m_Package == std::format("{:016X}", P.m_Instance.m_Value); })) S.m_bUse = false; }     // only the listed packages
                m_FitSources.push_back(std::move(S));
            }
            std::sort(m_FitSources.begin(), m_FitSources.end(), [](const auto& A, const auto& B) { return A.m_Package < B.m_Package; });
        }

        int                                                     m_FitDriven = 0, m_FitStill = 0, m_FitOutsideNow = 0, m_FitJointsOutside = 0;      // (joints kept: driven by the rig, no motion)
        std::string FitAnalyze() noexcept
        {
            using namespace xanimation;
            m_FitRows.clear(); m_FitFrames = 0; m_FitFree = 0; m_FitDriven = 0; m_FitStill = 0; m_FitOutsideNow = 0; m_FitJointsOutside = 0; m_bFitOpen = true;
            if (!UpdateJoints()) return "no compiled skeleton";
            auto* pDesc = Desc();
            int nUsed = 0, nStale = 0;
            for (const auto& S : m_FitSources) { nUsed += S.m_bUse && !S.m_bStale; nStale += S.m_bStale; for (const auto& C : S.m_E.m_Clips) if (S.m_bUse && !S.m_bStale) m_FitFrames += C.m_nFrames; }
            if (!nUsed) return m_FitSources.empty() ? "no package on this skeleton has evidence yet (compile a package that uses it)"
                                                    : std::format("no usable package ({} stale: their skeleton bones differ - recompile them)", nStale);
            const int N = int(m_JNames.size());
            std::vector<xmath::fquat> Samples; std::vector<std::array<int, 3>> Where;
            for (int b = 0; b < N; ++b)
            {
                const auto& L = m_JointRes.m_Limits[b];
                if (L.m_Type == joint_type::FREE) { ++m_FitFree; continue; }
                Samples.clear(); Where.clear();
                for (int s = 0; s < int(m_FitSources.size()); ++s)
                {
                    const auto& S = m_FitSources[s];
                    if (!S.m_bUse || S.m_bStale) continue;
                    for (int c = 0; c < int(S.m_E.m_Clips.size()); ++c)
                        for (int f = 0; f < S.m_E.m_Clips[c].m_nFrames; ++f) { Samples.push_back(S.m_E.m_Clips[c].m_Rotations[std::size_t(f) * N + b]); Where.push_back({ s, c, f }); }
                }
                if (m_JointRes.m_Source[b].starts_with("driven")) { ++m_FitDriven; continue; }      // a helper the rig moves: no limit from motion
                {   // no motion in the animations (a virtual bone, a bone they never use): keep its limit
                    float Most = 0; for (const auto& Q : Samples) Most = std::max(Most, 2.0f * std::acos(std::min(1.0f, std::abs(Q.Dot(Samples.front())))));
                    if (Samples.empty() || Most < 1.0f * xskeleton_joints::deg_v) { ++m_FitStill; continue; }
                }
                { int Out = 0; for (const auto& Q : Samples) Out += !IsInside(L, Q, 2e-3f); m_FitOutsideNow += Out; if (Out) ++m_FitJointsOutside; }     // how the current limits fit the motion
                jfit_row Rw; Rw.m_Bone = b;
                // the whole range the animations use, plus 2 degrees; a ball's ellipse turned to follow the motion (no runtime cost)
                Rw.m_New = FitFromSamples(L.m_Type, L.m_Rest, L.m_Frame, Samples, 2.0f * xskeleton_joints::deg_v, &Rw.m_Rep, L.m_Type == joint_type::BALL);
                Rw.m_New.m_Relaxed = L.m_Relaxed; Rw.m_New.m_SwingY = L.m_SwingY; Rw.m_New.m_SwingZ = L.m_SwingZ; Rw.m_New.m_Twist = L.m_Twist;
                // coverage: distinct poses (5 degree cells of the joint's swing and twist), not raw frames
                std::set<std::tuple<int, int, int>> Cells;
                for (const auto& Q : Samples)
                {
                    float Sy, Sz, Tw; bool Sg; details::SplitBall(JointRotation(L, Q), Sy, Sz, Tw, Sg);
                    const float C = 1.0f / (5.0f * xskeleton_joints::deg_v);
                    Cells.insert({ int(std::floor(Sy * C)), int(std::floor(Sz * C)), int(std::floor(Tw * C)) });
                }
                Rw.m_nCoverage = int(Cells.size());
                if (Rw.m_Rep.m_iWorst >= 0) { Rw.m_iSrc = Where[Rw.m_Rep.m_iWorst][0]; Rw.m_iClip = Where[Rw.m_Rep.m_iWorst][1]; Rw.m_iFrame = Where[Rw.m_Rep.m_iWorst][2]; }
                const auto* pO = pDesc->findJointOverride(m_JNames[b]);
                Rw.m_bProtected = false; (void)pO;          // every joint is set (reviewed or not)
                Rw.m_bChanges  = xskeleton_joints::Describe(Rw.m_New) != xskeleton_joints::Describe(L);
                Rw.m_bSelected = !Rw.m_bProtected && Rw.m_bChanges;
                m_FitRows.push_back(Rw);
            }
            m_FitKey = FitStateKey();
            std::string T = std::format("{} package(s), {} frames; now {} joint(s) have frames outside their limits ({} joint-frames); {} joint(s) set from their motion; kept as they were: {} free, {} driven by the rig, {} with no motion{}\n", nUsed, m_FitFrames, m_FitJointsOutside, m_FitOutsideNow
                , std::count_if(m_FitRows.begin(), m_FitRows.end(), [](const auto& R) { return R.m_bChanges; }), m_FitFree, m_FitDriven, m_FitStill, nStale ? std::format("; {} stale package(s) skipped", nStale) : "");
            for (const auto& Rw : m_FitRows)
                T += std::format("  {}: {} -> {} | outside {} of {} (worst {:.1f} deg) | off-model {} | coverage {} poses{}{}\n", m_JNames[Rw.m_Bone]
                    , xskeleton_joints::Describe(m_JointRes.m_Limits[Rw.m_Bone]), xskeleton_joints::Describe(Rw.m_New), Rw.m_Rep.m_nOutside, Rw.m_Rep.m_nSamples
                    , Rw.m_Rep.m_WorstExcess / xskeleton_joints::deg_v, Rw.m_Rep.m_nOffModel, Rw.m_nCoverage, Rw.m_bProtected ? " | reviewed: protected" : "", !Rw.m_bChanges ? " | no change (only off-model samples: check the frame)" : Rw.m_bSelected ? " | selected" : "");
            return T;
        }

        std::string FitApply() noexcept
        {
            if (m_FitRows.empty()) return "nothing to apply (Set constraints from animations first)";
            if (FitStateKey() != m_FitKey) return "the joints or the skeleton changed since the analysis: analyze again (stale proposal refused)";
            std::string Pk;
            for (const auto& S : m_FitSources) if (S.m_bUse && !S.m_bStale) Pk += (Pk.empty() ? "" : " ") + S.m_Package;
            int n = 0;
            const auto Err = CommitJointEdit("Joint limits fitted from clips", [&](desc& D) -> std::string
            {
                for (const auto& Rw : m_FitRows)
                {
                    if (!Rw.m_bSelected || !Rw.m_bChanges) continue;
                    if (Rw.m_bProtected) return std::format("'{}' is reviewed: analyze with IncludeReviewed to change it", m_JNames[Rw.m_Bone]);
                    xskeleton_desc::joint_override O;
                    const bool bOld = D.findJointOverride(m_JNames[Rw.m_Bone]) != nullptr;
                    if (bOld) O = *D.findJointOverride(m_JNames[Rw.m_Bone]); else O.m_BoneName = m_JNames[Rw.m_Bone];
                    xskeleton_joints::SetOverrideFields(O, Rw.m_New, O.m_bFrameSet);
                    {   // the fit may turn the frame (the ellipse follows the motion): then the override keeps the new frame
                        const auto& Fo = m_JointRes.m_Limits[Rw.m_Bone].m_Frame; const auto& Fn = Rw.m_New.m_Frame;
                        if (std::abs(Fo.m_X * Fn.m_X + Fo.m_Y * Fn.m_Y + Fo.m_Z * Fn.m_Z + Fo.m_W * Fn.m_W) < 1.0f - 1e-7f) O.m_bFrameSet = true;
                        if (O.m_bFrameSet) O.m_Frame = Rw.m_New.m_Frame;
                    }
                    O.m_Source = xskeleton_desc::joint_source::FITTED;
                    O.m_Provenance = std::format("set from animations: packages {} ({} frames)", Pk, m_FitFrames);
                    if (bOld) *D.findJointOverride(m_JNames[Rw.m_Bone]) = O; else D.m_JointOverrides.push_back(O);
                    ++n;
                }
                return n ? std::string{} : std::string("no selected row changes anything");
            });
            if (!Err.empty()) return Err;
            m_FitRows.clear(); m_JointKey.clear();
            return std::format("{} joint(s) set from the animations (one undo step)", n);
        }

        // the worst frame of a proposal row becomes the test pose (never saved)
        std::string FitShowWorst(const std::string& Bone) noexcept
        {
            for (const auto& Rw : m_FitRows)
            {
                if (Rw.m_Bone < 0 || m_JNames[Rw.m_Bone] != Bone || Rw.m_iSrc < 0) continue;
                const auto& C = m_FitSources[Rw.m_iSrc].m_E.m_Clips[Rw.m_iClip];
                m_TestPose = m_JRest;
                for (int i = 0; i < int(m_JNames.size()); ++i) m_TestPose.m_Rotation[i] = C.m_Rotations[std::size_t(Rw.m_iFrame) * m_JNames.size() + i];
                m_bTestPose = true; m_bJointsMode = true; m_Selected = { Rw.m_Bone };
                return std::format("test pose = '{}' frame {} (package {}), the worst for {}", C.m_Name, Rw.m_iFrame, m_FitSources[Rw.m_iSrc].m_Package, Bone);
            }
            return std::format("no proposal row for '{}' (Analyze clips first)", Bone);
        }

        // the hinge axis (z) snapped to the axis the clips bend this joint about (the principal axis of its rotations from rest)
        bool FrameFromClips(int b, xmath::fquat& Out)
        {
            if (m_FitSources.empty()) FitLoadSources();
            const int N = int(m_JNames.size());
            if (b < 0 || b >= N) return false;
            double M[3][3] = {}; double n = 0;
            std::vector<xmath::fvec3> V;
            // a hinge bends about an axis across the bone: the twist about the long axis (x) is taken out before the principal axis
            const auto Xb = (m_JointRes.m_Limits[b].m_Frame * xmath::fvec3(1, 0, 0)).NormalizeSafeCopy();
            for (const auto& S : m_FitSources)
            {
                if (!S.m_bUse || S.m_bStale) continue;
                for (const auto& C : S.m_E.m_Clips)
                    for (int f = 0; f < C.m_nFrames; ++f)
                    {
                        auto v = xanimation::details::LogQ(xanimation::details::Canon(m_JRest.m_Rotation[b].ConjugateCopy() * C.m_Rotations[std::size_t(f) * N + b]));
                        v = v - Xb * v.Dot(Xb);
                        V.push_back(v);
                        const double a[3] = { v.m_X, v.m_Y, v.m_Z };
                        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) M[i][j] += a[i] * a[j];
                        n += v.Length();
                    }
            }
            if (V.empty() || n / V.size() < 2.0 * xskeleton_joints::deg_v) return false;     // the clips barely move it: nothing to say
            double a[3] = { 0, 0, 1 };
            for (int it = 0; it < 50; ++it)
            {
                double r[3] = {};
                for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r[i] += M[i][j] * a[j];
                const double l = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]); if (l < 1e-12) return false;
                for (int i = 0; i < 3; ++i) a[i] = r[i] / l;
            }
            xmath::fvec3 Ax{ static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2]) };
            double Sgn = 0; for (const auto& v : V) Sgn += v.Dot(Ax);
            if (Sgn < 0) Ax = Ax * -1.0f;                                       // bending the way the clips mostly bend is +z
            const auto& L = m_JointRes.m_Limits[b];
            const auto X = (L.m_Frame * xmath::fvec3(1, 0, 0)).NormalizeSafeCopy();
            auto Z = Ax - X * Ax.Dot(X);
            if (Z.LengthSq() < 1e-6f) return false;
            Z = Z.NormalizeCopy();
            const auto Y = Z.Cross(X).NormalizeCopy();
            Out = xanimation::QuatFromBasis(X, Y, X.Cross(Y).NormalizeCopy()).NormalizeCopy();
            return true;
        }

        // the hinge axis snapped to the bend the test pose shows at this joint (between the parent's segment and the bone's)
        bool FrameFromPoseBend(int b, xmath::fquat& Out) const
        {
            if (!m_bTestPose || b < 0 || m_JParents[b] < 0) return false;
            const int c = FirstChild(b);
            if (c < 0) return false;
            std::vector<xmath::fquat> R; std::vector<xmath::fvec3> P;
            xanimation::details::WorldRP(xanimation::skeleton_view{ m_JParents }, m_TestPose, R, P);
            const auto d1 = (P[b] - P[m_JParents[b]]).NormalizeSafeCopy(), d2 = (P[c] - P[b]).NormalizeSafeCopy();
            const auto n = d1.Cross(d2);
            if (n.Length() < std::sin(3.0f * xskeleton_joints::deg_v)) return false;          // not bent enough to say which way
            const auto& L = m_JointRes.m_Limits[b];
            const auto Xw = (R[b] * L.m_Frame) * xmath::fvec3(1, 0, 0);
            auto Zw = n - Xw * n.Dot(Xw);
            if (Zw.LengthSq() < 1e-8f) return false;
            Zw = Zw.NormalizeCopy();
            const auto Yw = Zw.Cross(Xw).NormalizeCopy();
            Out = (R[b].ConjugateCopy() * xanimation::QuatFromBasis(Xw, Yw, Xw.Cross(Yw).NormalizeCopy())).NormalizeCopy();
            return true;
        }

        // Include this pose: the proposal for the selected joint from the pose it is in now (its limit lifted while pulling)
        void UpdateIncludeProposal() noexcept
        {
            using namespace xanimation;
            m_bJIncludeValid = false;
            const int b = m_JIncludeBone;
            if (!m_bJInclude || b < 0 || b >= int(m_JNames.size()) || !m_bTestPose) return;
            const auto& L = m_JointRes.m_Limits[b];
            const auto  Q = m_TestPose.m_Rotation[b];
            constexpr float Margin = 2.0f * 3.14159265f / 180.0f;
            if (m_bJIncludeBall && L.m_Type == joint_type::HINGE)
            {
                auto S = LimitBoundarySamples(L, 16); S.push_back(Q);
                m_JIncludeProposal = FitFromSamples(joint_type::BALL, L.m_Rest, L.m_Frame, S, Margin, &m_JIncludeRep);
            }
            else if (L.m_Type == joint_type::FREE)
            {   // nothing yet: a ball around rest and this pose
                const xmath::fquat Rs[2] = { L.m_Rest, Q };
                frame_confidence C;
                m_JIncludeProposal = FitFromSamples(joint_type::BALL, L.m_Rest, SuggestFrame(m_JParents, m_JRest, b, C), std::span<const xmath::fquat>(Rs, 2), Margin, &m_JIncludeRep);
            }
            else m_JIncludeProposal = ProposeExpansion(L, std::span<const xmath::fquat>(&Q, 1), Margin, &m_JIncludeRep);
            m_bJIncludeValid = true;
        }
        std::string IncludeAccept(bool bSym) noexcept
        {
            UpdateIncludeProposal();
            if (!m_bJIncludeValid) return "Include this pose: pull the chain first";
            const auto R = CommitJointLimit(m_JNames[m_JIncludeBone], JointSetArgs(m_JIncludeProposal), bSym);
            m_bJInclude = m_bJIncludeBall = false; m_JointKey.clear();
            return R;
        }

        // the guided check of the selected joint: bend, extend, twist (parent held), then the other side; asks at the end
        void StepCheck() noexcept
        {
            using namespace xanimation;
            if (m_JCheckT < 0 || m_JCheckBone < 0 || m_JCheckBone >= int(m_JNames.size())) return;
            m_JCheckT += std::min(ImGui::GetIO().DeltaTime, 0.1f);
            const auto& L = m_JointRes.m_Limits[m_JCheckBone];
            const int nAxes = L.m_Type == joint_type::HINGE ? 1 : L.m_Type == joint_type::BALL ? 3 : 0;
            constexpr float Phase = 1.6f;
            const int   Ph = int(m_JCheckT / Phase);
            const float s  = std::sin((m_JCheckT - Ph * Phase) / Phase * 6.2831853f);
            m_TestPose = m_JRest; m_bTestPose = true;
            if (Ph < nAxes)
            {
                xmath::fquat J;
                if (L.m_Type == joint_type::HINGE) { const float m = 0.5f * (L.m_HingeMin + L.m_HingeMax), h = 0.5f * (L.m_HingeMax - L.m_HingeMin); J = details::AxisAngle(details::AxZ, m + h * s); m_JCheckLabel = "bend and extend through the hinge range"; }
                else if (Ph == 0) { J = details::MakeBall(L.m_SwingCy + (L.m_SwingY == axis_motion::LIMITED ? L.m_SwingRy : 0.0f) * s, L.m_SwingCz, L.m_TwistCentre); m_JCheckLabel = "swing along y"; }
                else if (Ph == 1) { J = details::MakeBall(L.m_SwingCy, L.m_SwingCz + (L.m_SwingZ == axis_motion::LIMITED ? L.m_SwingRz : 0.0f) * s, L.m_TwistCentre); m_JCheckLabel = "swing along z"; }
                else { J = details::MakeBall(L.m_SwingCy, L.m_SwingCz, L.m_TwistCentre + (L.m_Twist == axis_motion::LIMITED ? std::min(L.m_TwistHalf, 3.0f) : 0.0f) * s); m_JCheckLabel = "twist"; }
                m_TestPose.m_Rotation[m_JCheckBone] = LocalRotation(L, J);
                m_JCheckLabel = std::format("Checking {} ({}/{}): {}", m_JNames[m_JCheckBone], Ph + 1, nAxes + 1, m_JCheckLabel);
            }
            else if (Ph == nAxes) m_JCheckLabel = std::format("Checking {} ({}/{}): the other side (ghost) should mirror it", m_JNames[m_JCheckBone], nAxes + 1, nAxes + 1);
            else { m_JCheckT = -2; m_bTestPose = false; m_JCheckLabel = std::format("Did {} look right? Mark it reviewed in the Joint Limits panel.", m_JNames[m_JCheckBone]); }
        }

        // a limit's shape: a ball's swing ring (spokes) and twist arc, a hinge's arc; dashed while not reviewed
        void DrawLimitShape(ImDrawList* pDraw, const ImVec2& Min, const ImVec2& Size, const joint_draw_ctx& K, const xanimation::joint_limit& L, const xanimation::joint_eval& Eval
                           , ImU32 Base, float Thick, bool bDashed, bool bSpokes) const noexcept
        {
            using namespace xanimation;
            const ImU32 Hot = IM_COL32(255, 80, 60, 255);
            auto Line = [&](const xmath::fvec3& A, const xmath::fvec3& B, ImU32 Col, float T) { ImVec2 a, bb; if (ProjectView(A, Min, Size, a) && ProjectView(B, Min, Size, bb)) pDraw->AddLine(a, bb, Col, T); };
            auto Poly = [&](const std::vector<xmath::fvec3>& Pts, ImU32 Col, bool bLoop)
            {
                const int n = int(Pts.size());
                for (int i = 0; i + 1 < n + (bLoop ? 1 : 0); ++i) if (!bDashed || (i & 1) == 0) Line(Pts[i], Pts[(i + 1) % n], Col, Thick);
            };
            if (L.m_Type == joint_type::BALL)
            {
                std::vector<xmath::fvec3> Ring;
                for (int k = 0; k < 48; ++k) { float Sy, Sz; SwingBoundary(L, k * 6.2831853f / 48, Sy, Sz); Ring.push_back(ConePoint(K, Sy, Sz)); }
                const ImU32 Col = (Eval.m_Faces & joint_face::SWING) ? Hot : Base;
                if (bSpokes)        // the selected joint: the cone filled, so its shape reads while it is being changed (Tomas 2026-11-28)
                {
                    const ImU32 Fill = (Eval.m_Faces & joint_face::SWING) ? IM_COL32(255, 80, 60, 45) : IM_COL32(90, 150, 255, 38);      // (soft blue: the swing; green/red is the twist disk)
                    ImVec2 a0, a1, a2;
                    if (ProjectView(K.P0, Min, Size, a0))
                        for (int k = 0; k < 48; ++k) if (ProjectView(Ring[k], Min, Size, a1) && ProjectView(Ring[(k + 1) % 48], Min, Size, a2)) pDraw->AddTriangleFilled(a0, a1, a2, Fill);
                }
                Poly(Ring, Col, true);
                if (bSpokes) for (int k = 0; k < 48; k += 12) Line(K.P0, Ring[k], Col, 1.0f);
                if (L.m_Twist == axis_motion::LIMITED && L.m_TwistHalf < 3.14f && !bSpokes)      // (the selected joint's twist is the disk)
                {
                    std::vector<xmath::fvec3> Arc;
                    for (int k = 0; k <= 16; ++k) Arc.push_back(TwistPoint(K, L.m_TwistCentre - L.m_TwistHalf + 2 * L.m_TwistHalf * k / 16));
                    Poly(Arc, (Eval.m_Faces & joint_face::TWIST) ? Hot : Base, false);
                }
            }
            else if (L.m_Type == joint_type::HINGE)
            {
                std::vector<xmath::fvec3> Arc;
                for (int k = 0; k <= 32; ++k) Arc.push_back(HingePoint(K, L.m_HingeMin + (L.m_HingeMax - L.m_HingeMin) * k / 32));
                Poly(Arc, Base, false);
                Line(K.P0, Arc.front(), (Eval.m_Faces & joint_face::HINGE_LOW) ? Hot : Base, std::max(1.0f, Thick - 0.5f));
                Line(K.P0, Arc.back(),  (Eval.m_Faces & joint_face::HINGE_HIGH) ? Hot : Base, std::max(1.0f, Thick - 0.5f));
            }
        }

        // The selected joint's relaxed pose and twist, each named on screen (Tomas 2026-11-28: "I do not see anything about the rest position...
        // and the twist ... is not clearer"): Relaxed = a dashed ghost bone with a roll tick; Twist = a full ring around the bone, the allowed arc
        // thick green, the rest dim red, the current twist a white tick with its degrees.
        void DrawRelaxedAndTwist(ImDrawList* pDraw, const ImVec2& Min, const ImVec2& Size, const joint_draw_ctx& K, const xanimation::joint_limit& L) const noexcept
        {
            using namespace xanimation;
            auto P = [&](const xmath::fvec3& V, ImVec2& O) { return ProjectView(V, Min, Size, O); };
            constexpr float R2D = 57.29578f;
            auto Text = [&](ImVec2 Pt, ImU32 Col, const std::string& S) { if (!m_CProps.m_Test.m_bShowLabels) return;  const ImVec2 Sz = ImGui::CalcTextSize(S.c_str()); pDraw->AddRectFilled(ImVec2(Pt.x - 3, Pt.y - 2), ImVec2(Pt.x + Sz.x + 3, Pt.y + Sz.y + 2), IM_COL32(20, 20, 20, 190), 3.0f); pDraw->AddText(Pt, Col, S.c_str()); };
            // the relaxed pose: a solid cyan arrow (where the bone returns when nothing acts on it: L.m_Relaxed, world = Ap J X) with a flat
            // paddle for a head - the paddle's face shows the relaxed twist (roll), which a plain line cannot
            {
                const auto Rd = (K.Ap * L.m_Relaxed) * xmath::fvec3(1, 0, 0), Ru = (K.Ap * L.m_Relaxed) * xmath::fvec3(0, 1, 0);
                const ImU32 Cy = IM_COL32(40, 240, 255, 255), CyF = IM_COL32(40, 240, 255, 190);
                const float Ln = K.Len * 1.15f, Hw = K.Len * 0.10f, Hh = K.Len * 0.22f;
                const auto Base = K.P0 + Rd * (Ln - Hh), Tip = K.P0 + Rd * Ln;
                ImVec2 a, b0, q0, q1, q2, q3;
                if (P(K.P0, a) && P(Base, b0))
                {
                    pDraw->AddLine(a, b0, IM_COL32(0, 0, 0, 160), 6.5f); pDraw->AddLine(a, b0, Cy, 4.0f);       // the shaft (on a dark outline: it reads over the skin)
                    if (P(Base + Ru * Hw, q0) && P(Base - Ru * Hw, q1) && P(Tip - Ru * Hw, q2) && P(Tip + Ru * Hw, q3))
                    {
                        const ImVec2 Quad[4] = { q0, q1, q2, q3 };
                        pDraw->AddConvexPolyFilled(Quad, 4, CyF);        // the paddle: its flat face turns with the relaxed twist
                        pDraw->AddPolyline(Quad, 4, Cy, ImDrawFlags_Closed, 2.0f);
                    }
                    ImVec2 t; if (P(Tip + Rd * (K.Len * 0.06f), t)) Text(ImVec2(t.x + 6, t.y - 7), Cy, L.m_Tone > 0.001f ? std::format("Relaxed - returns with {:.0f}%", L.m_Tone * 100.0f) : std::string("Relaxed - no return pull"));
                }
            }
            // the twist: a full ring; allowed arc thick green, forbidden dim red, the current twist a white tick
            if (L.m_Type == joint_type::BALL)
            {
                const float R = 0.5f, R0 = 0.28f;      // a flat disk with a hole, around the bone (outer, inner edge); the handles sit on it (0.39)
                const bool  bLim = L.m_Twist == axis_motion::LIMITED && L.m_TwistHalf < 3.14f, bLock = L.m_Twist == axis_motion::LOCKED;
                const float Lo = bLock ? L.m_TwistCentre : bLim ? L.m_TwistCentre - L.m_TwistHalf : -3.14159265f, Hi = bLock ? L.m_TwistCentre : bLim ? L.m_TwistCentre + L.m_TwistHalf : 3.14159265f;
                ImVec2 A, B, C0, D0;
                for (int k = 0; k < 64; ++k)
                {
                    const float a0 = -3.14159265f + 6.2831853f * k / 64, a1 = -3.14159265f + 6.2831853f * (k + 1) / 64, am = 0.5f * (a0 + a1);
                    const bool bIn = am >= Lo && am <= Hi;
                    if (P(TwistPoint(K, a0, R0), A) && P(TwistPoint(K, a1, R0), B) && P(TwistPoint(K, a1, R), C0) && P(TwistPoint(K, a0, R), D0))
                    {
                        const ImVec2 Q[4] = { A, B, C0, D0 };
                        pDraw->AddConvexPolyFilled(Q, 4, bIn ? IM_COL32(120, 230, 140, 95) : IM_COL32(230, 70, 60, 70));     // semi-transparent: allowed green, the rest red
                        pDraw->AddLine(D0, C0, bIn ? IM_COL32(120, 230, 140, 220) : IM_COL32(230, 90, 80, 160), 1.5f);       // the outer edge
                    }
                }
                for (const float Edge : { Lo, Hi }) if (bLim && P(TwistPoint(K, Edge, R0), A) && P(TwistPoint(K, Edge, R), B)) pDraw->AddLine(A, B, IM_COL32(120, 230, 140, 255), 3.0f);     // the range's two ends
                ImVec2 C, T; const float Tw = K.Twist;
                if (P(TwistPoint(K, Tw, R0 * 0.85f), C) && P(TwistPoint(K, Tw, R * 1.15f), T))
                {
                    const bool bOk = Tw >= Lo - 1e-3f && Tw <= Hi + 1e-3f;
                    pDraw->AddLine(C, T, bOk ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 80, 60, 255), 3.0f);      // the twist now, across the disk
                    Text(ImVec2(T.x + 6, T.y - 7), bOk ? IM_COL32(230, 230, 230, 255) : IM_COL32(255, 120, 100, 255)
                       , bLock ? std::format("Twist now {:.0f} deg (locked)", Tw * R2D) : bLim ? std::format("Twist now {:.0f} deg (allowed {:.0f} to {:.0f})", Tw * R2D, Lo * R2D, Hi * R2D) : std::format("Twist now {:.0f} deg (free)", Tw * R2D));
                }
            }
        }

        // a joint's state as a tag (not colour alone): R reviewed, * changed since review, ? frame to confirm, ! outside its limit
        std::string JointTag(int b, const xanimation::joint_eval& Eval) const
        {
            auto* pDesc = const_cast<session*>(this)->Desc();
            std::string T;
            if (pDesc) if (const auto* pO = pDesc->findJointOverride(m_JNames[b]); pO)
            {
                if (pO->m_Review == xskeleton_desc::joint_review::REVIEWED) T += "R";
                if (pO->m_Review == xskeleton_desc::joint_review::NEEDS_REVIEW) T += "*";
            }
            if (m_JointRes.m_Source[b].find("frame needs confirmation") != std::string::npos) T += "?";
            if (!Eval.m_bInside) T += "!";
            return T;
        }

        void DrawJointOverlay(const ImVec2& Min, const ImVec2& Size, float Scale, const ImVec2& Mouse) noexcept
        {
            using namespace xanimation;
            auto* pDraw = ImGui::GetWindowDrawList();
            if (!UpdateJoints() || m_Scaled.size() != m_JNames.size() || m_CurR.size() != m_JNames.size()) return;
            StepCheck();
            auto Text = [&](ImVec2 P, ImU32 Col, const std::string& S)       // text on a dark backing: readable over the floor and the bones
            {
                const ImVec2 Sz = ImGui::CalcTextSize(S.c_str());
                pDraw->AddRectFilled(ImVec2(P.x - 3, P.y - 2), ImVec2(P.x + Sz.x + 3, P.y + Sz.y + 2), IM_COL32(20, 20, 20, 190), 3.0f);
                pDraw->AddText(P, Col, S.c_str());
            };
            const auto Status = m_EditMode == edit_ik_v ? std::string(m_bTestPose ? "IK - test pose, not saved (Reset it in Test pose, left)" : "IK - drag the orange handle to pull a bone; Feet planted (Test pose, left) holds the Plant limbs") : std::format("Joint limits {} - {}", Desc()->m_JointLimits == xskeleton_desc::joint_limits_mode::ON ? "on" : "off (preview)"
                                           , m_bJInclude ? "INCLUDE THIS POSE: pull the chain; only this joint's limit is lifted (Include / Cancel in the panel)"
                                           : m_bTestPose ? "preview pose, not saved (Reset it in Test pose, left)" : SelectedJoint() < 0 ? "click a bone to test its joint" : "drag a handle to edit, the orange one to test");
            const bool bWords = m_CProps.m_Test.m_bShowLabels;      // (ShowLabels off: no words in the view but the hover tips)
            if (bWords) Text(ImVec2(Min.x + 8, Min.y + 8), IM_COL32(255, 230, 150, 255), Status);
            if (bWords && m_JCheckT != -1 && !m_JCheckLabel.empty()) Text(ImVec2(Min.x + 8, Min.y + 30), IM_COL32(170, 230, 255, 255), m_JCheckLabel);

            const int b = SelectedJoint();
            auto* pDesc = Desc();
            auto Reviewed = [&](int j) { const auto* pO = pDesc->findJointOverride(m_JNames[j]); return pO && pO->m_Review == xskeleton_desc::joint_review::REVIEWED; };
            auto LocalOf  = [&](int j) { return m_bTestPose && j < m_TestPose.count() ? m_TestPose.m_Rotation[j] : m_JRest.m_Rotation[j]; };

            const bool bLimits = m_EditMode != edit_ik_v;      // (Tomas 2026-11-30: "When Editing IK we should not see the Constraints in the viewport")
            // the filter: other joints drawn thin, no handles (Selected: only the selected joint)
            if (bLimits && m_JFilter != joint_filter::SELECTED)
            {
                std::vector<std::uint8_t> Show(m_JNames.size(), 0);
                if (m_JFilter == joint_filter::ALL) std::fill(Show.begin(), Show.end(), std::uint8_t(1));
                else if (m_JFilter == joint_filter::ATTENTION) for (const auto& A : JointAttention()) Show[A.m_Bone] = 1;
                else if (b >= 0)
                {
                    for (int a = m_JParents[b]; a >= 0; a = m_JParents[a]) Show[a] = 1;
                    for (int a = FirstChild(b); a >= 0; a = FirstChild(a)) Show[a] = 1;
                }
                int nDrawn = 0;
                for (int j = 0; j < int(m_JNames.size()) && nDrawn < 200; ++j)
                {
                    if (!Show[j] || j == b || m_JointRes.m_Limits[j].m_Type == joint_type::FREE) continue;
                    const auto& L = m_JointRes.m_Limits[j];
                    const auto  Ev = Evaluate(L, LocalOf(j), 2e-3f);
                    DrawLimitShape(pDraw, Min, Size, JointCtx(j, L, LocalOf(j)), L, Ev, IM_COL32(150, 170, 200, 170), 1.0f, !Reviewed(j), false);
                    if (const auto Tag = JointTag(j, Ev); !Tag.empty() && m_CProps.m_Test.m_bShowLabels) { ImVec2 S; if (ProjectView(m_Scaled[j].m_Position, Min, Size, S)) Text(ImVec2(S.x + 6, S.y - 16), IM_COL32(255, 220, 120, 255), Tag); }
                    ++nDrawn;
                }
            }

            m_bPullHover = m_bTwistHover = m_bSwivelHover = false; m_JHandleHover = -1; m_JHandles.clear(); m_PinHover = -1; m_PinHeads.clear();
            // the pins (red): a head and a needle at each pinned bone, its name and what it holds - drawn whatever is selected; the head is a
            // button: click it and the pin goes (Tomas 2026-11-30)
            for (const auto& Pn : m_Pins)
            {
                ImVec2 Ps; if (Pn.m_Bone < 0 || Pn.m_Bone >= int(m_Scaled.size()) || !ProjectView(m_Scaled[Pn.m_Bone].m_Position, Min, Size, Ps)) continue;
                const ImVec2 Hd(Ps.x + 9, Ps.y - 17);
                const float dx = Mouse.x - Hd.x, dy = Mouse.y - Hd.y;
                const bool bIn = Hd.x >= Min.x && Hd.y >= Min.y && Hd.x <= Min.x + Size.x && Hd.y <= Min.y + Size.y;      // (a head outside the view is no button)
                const bool bHot = bIn && m_PinHover < 0 && !m_bPulling && !m_bTwisting && !m_bSwiveling && m_JDrag < 0 && dx * dx + dy * dy < 81.0f;
                if (bHot) m_PinHover = Pn.m_Bone;
                if (bIn) m_PinHeads.push_back({ Pn.m_Bone, Hd });
                const ImU32 Rd = IM_COL32(255, 70, 70, 255);
                pDraw->AddLine(Ps, ImVec2(Ps.x + 8, Ps.y - 14), IM_COL32(20, 20, 20, 255), 4.0f); pDraw->AddLine(Ps, ImVec2(Ps.x + 8, Ps.y - 14), IM_COL32(230, 230, 230, 255), 2.0f);
                pDraw->AddCircleFilled(Hd, bHot ? 8.0f : 6.0f, Rd); pDraw->AddCircle(Hd, bHot ? 8.0f : 6.0f, IM_COL32(20, 20, 20, 255), 0, 1.5f);
                if (bHot) { pDraw->AddLine(ImVec2(Hd.x - 4, Hd.y - 4), ImVec2(Hd.x + 4, Hd.y + 4), IM_COL32(255, 255, 255, 255), 2.0f); pDraw->AddLine(ImVec2(Hd.x - 4, Hd.y + 4), ImVec2(Hd.x + 4, Hd.y - 4), IM_COL32(255, 255, 255, 255), 2.0f); }
                if (m_CProps.m_Test.m_bShowLabels) pDraw->AddText(ImVec2(Ps.x + 18, Ps.y - 24), Rd, (Pn.m_Mode == 1 ? "pin (position)" : Pn.m_Mode == 2 ? "pin (rotation)" : "pin"));
                if (bHot) Text(ImVec2(Mouse.x + 14, Mouse.y + 12), IM_COL32(255, 255, 255, 255), std::format("{} pinned - click: remove the pin", m_JNames[std::size_t(Pn.m_Bone)]));
            }
            if (b < 0) { m_PullEff = -1; return; }
            const auto  Local = LocalOf(b);
            const bool  bReviewed = Reviewed(b);
            const ImU32 Base = bReviewed ? IM_COL32(120, 230, 140, 255) : IM_COL32(120, 190, 255, 255);

            if (bLimits) {      // (IK mode: none of the limit drawing below)
            // the limit shown: the drag's preview, the Include proposal (over the old one, dimmed), a pending frame, or the resolved limit
            if (m_bJInclude && m_JIncludeBone == b) UpdateIncludeProposal();
            const auto& Resolved = m_JointRes.m_Limits[b];
            xanimation::joint_limit L = m_JDrag >= 0 ? m_JPreview : (m_bJInclude && m_bJIncludeValid && m_JIncludeBone == b) ? m_JIncludeProposal : Resolved;
            const auto  K    = JointCtx(b, L, Local);
            const auto  Eval = Evaluate(L, Local, 2e-3f);
            if (L.m_Type != Resolved.m_Type || m_JDrag >= 0 || (m_bJInclude && m_JIncludeBone == b))
                DrawLimitShape(pDraw, Min, Size, JointCtx(b, Resolved, Local), Resolved, Evaluate(Resolved, Local, 2e-3f), IM_COL32(160, 160, 160, 150), 1.0f, true, false);   // the old one
            DrawLimitShape(pDraw, Min, Size, K, L, Eval, m_bJInclude ? IM_COL32(255, 210, 90, 255) : Base, 2.0f, !bReviewed && m_JDrag < 0, true);
            if (m_bJFramePending && m_JFrameBone == b)
            {   // the pending frame: the envelope rotated with it (solid orange) and kept where it is (dotted cyan)
                auto Rot = Resolved; Rot.m_Frame = m_JFrameNew;
                DrawLimitShape(pDraw, Min, Size, JointCtx(b, Rot, Local), Rot, Evaluate(Rot, Local, 2e-3f), IM_COL32(255, 150, 60, 230), 1.5f, false, false);
                auto Keep = FitFromSamples(Resolved.m_Type == joint_type::HINGE ? joint_type::HINGE : joint_type::BALL, Resolved.m_Rest, m_JFrameNew, LimitBoundarySamples(Resolved), 0.0f);
                DrawLimitShape(pDraw, Min, Size, JointCtx(b, Keep, Local), Keep, Evaluate(Keep, Local, 2e-3f), IM_COL32(90, 220, 255, 230), 1.5f, true, false);
            }

            // the frame's axes: x the long axis (red), y (green), z the hinge axis (blue)
            {
                const auto& Fq = (m_bJFramePending && m_JFrameBone == b) ? m_JFrameNew : L.m_Frame;
                const auto ParentR = m_JParents[b] >= 0 ? m_CurR[m_JParents[b]] : xmath::fquat::fromIdentity();
                const auto Ap = (ParentR * L.m_Rest * Fq).NormalizeCopy();
                const xmath::fvec3 Ax[3] = { {1, 0, 0}, {0, 1, 0}, {0, 0, 1} };
                const ImU32 Cols[3] = { IM_COL32(230, 70, 70, 220), IM_COL32(80, 220, 80, 220), IM_COL32(80, 130, 255, 220) };
                for (int i = 0; i < 3; ++i) { ImVec2 a, e; if (ProjectView(K.P0, Min, Size, a) && ProjectView(K.P0 + (Ap * Ax[i]) * (K.Len * 0.35f), Min, Size, e)) pDraw->AddLine(a, e, Cols[i], 2.0f); }
            }

            // the other side's ghost while symmetry would change it (a handle drag, Include, the check's last step)
            std::vector<std::string_view> Views(m_JNames.begin(), m_JNames.end());
            const int Other = FindMirrorBone(Views, b);
            const bool bSym = m_bJointSymmetry && Other >= 0 && Other != b;
            if (bSym && (m_JDrag >= 0 || m_bJInclude || m_JCheckT >= 0))
            {
                int Dst = -1; xanimation::joint_limit M;
                if (MirrorPreview(b, L, Dst, M) && Dst >= 0 && Dst < int(m_Scaled.size()))
                {
                    DrawLimitShape(pDraw, Min, Size, JointCtx(Dst, M, LocalOf(Dst)), M, Evaluate(M, LocalOf(Dst), 2e-3f), IM_COL32(220, 160, 255, 200), 1.5f, true, false);
                    ImVec2 S; if (m_CProps.m_Test.m_bShowLabels && ProjectView(m_Scaled[Dst].m_Position, Min, Size, S)) Text(ImVec2(S.x + 8, S.y + 8), IM_COL32(220, 180, 255, 255), std::format("{} (mirrored)", m_JNames[Dst]));
                }
            }

            // where the bone points now
            {
                const auto Now = (m_CurR[b] * L.m_Frame) * xmath::fvec3(1, 0, 0);
                ImVec2 a, e; if (ProjectView(K.P0, Min, Size, a) && ProjectView(K.P0 + Now * K.Len, Min, Size, e))
                {
                    pDraw->AddLine(a, e, Eval.m_bInside ? IM_COL32(255, 220, 80, 255) : IM_COL32(255, 80, 60, 255), 2.5f);
                    if (m_CProps.m_Test.m_bShowLabels) Text(ImVec2(e.x + 6, e.y - 7), Eval.m_bInside ? IM_COL32(255, 220, 80, 255) : IM_COL32(255, 120, 100, 255), Eval.m_bInside ? "Bone now" : "Bone now - outside its limit");
                }
            }
            DrawRelaxedAndTwist(pDraw, Min, Size, K, L);      // (step 2 of the joint limit controls design: the relaxed pose seen, the twist readable)

            // the handles (not while pulling, checking or including)
            const bool bHandles = !m_bPulling && m_JCheckT < 0 && !m_bJInclude && !(m_bJFramePending && m_JFrameBone == b);
            if (bHandles)
                for (int k = 0; k < JH_COUNT; ++k)
                {
                    if (!HandleUsed(L, k)) continue;
                    ImVec2 S; if (!ProjectView(HandlePoint(K, L, k), Min, Size, S)) continue;
                    m_JHandles.push_back({ k, S });
                    const float dx = Mouse.x - S.x, dy = Mouse.y - S.y;
                    bool bNear = dx * dx + dy * dy < 64.0f;
                    if (k == JH_ROLL && !bNear && m_JHandleHover < 0)      // the rotate ring: anywhere within 7 px of it
                        for (int t = 0; t < 32 && !bNear; ++t)
                        {
                            const float a0 = t * 6.2831853f / 32, a1 = (t + 1) * 6.2831853f / 32, r = RollRing(L);
                            ImVec2 Q0, Q1;
                            if (!ProjectView(ConePoint(K, L.m_SwingCy + r * std::cos(a0), L.m_SwingCz + r * std::sin(a0)), Min, Size, Q0) || !ProjectView(ConePoint(K, L.m_SwingCy + r * std::cos(a1), L.m_SwingCz + r * std::sin(a1)), Min, Size, Q1)) continue;
                            const float ex = Q1.x - Q0.x, ey = Q1.y - Q0.y, l2 = std::max(ex * ex + ey * ey, 1e-6f);
                            const float u = std::clamp(((Mouse.x - Q0.x) * ex + (Mouse.y - Q0.y) * ey) / l2, 0.0f, 1.0f);
                            const float fx = Q0.x + ex * u - Mouse.x, fy = Q0.y + ey * u - Mouse.y;
                            bNear = fx * fx + fy * fy < 49.0f;
                        }
                    if (k == JH_ROLL && m_JHandleHover >= 0 && m_JDrag < 0) bNear = false;
                    const bool bHot = m_JDrag == k || (m_JDrag < 0 && bNear);
                    if (bHot && m_JDrag < 0) m_JHandleHover = k;
                    // each handle in the colour and shape of what it edits (Tomas 2026-11-28: "they all look the same"): the cone's radii blue
                    // (y a circle, z a diamond, an arrow out of the cone), its centre a blue square with a cross, the twist ends green triangles on
                    // the green disk, the hinge ends orange bars, the relaxed arrow's tip a cyan diamond; a short word beside each
                    const float R = bHot ? 7.0f : 5.5f;
                    const ImU32 Dk = IM_COL32(20, 20, 20, 255);
                    const ImU32 Col = k == JH_ROLL ? IM_COL32(40, 70, 210, 255) : k <= JH_CENTRE ? IM_COL32(90, 150, 255, 255) : k <= JH_TW_HI ? IM_COL32(120, 230, 140, 255) : k <= JH_H_MAX ? IM_COL32(255, 170, 60, 255) : IM_COL32(40, 240, 255, 255);
                    const ImU32 Fill = bHot ? IM_COL32(255, 255, 255, 255) : Col;
                    const char* pWord = nullptr;
                    ImVec2 Cs; const bool bCs = ProjectView(HandlePoint(K, L, JH_CENTRE), Min, Size, Cs);
                    auto Diamond = [&](float r) { const ImVec2 Q[4] = { ImVec2(S.x, S.y - r), ImVec2(S.x + r, S.y), ImVec2(S.x, S.y + r), ImVec2(S.x - r, S.y) }; pDraw->AddConvexPolyFilled(Q, 4, Fill); pDraw->AddPolyline(Q, 4, Dk, ImDrawFlags_Closed, 1.5f); };
                    switch (k)
                    {
                    case JH_RY_P: case JH_RY_N: case JH_RZ_P: case JH_RZ_N:
                        if (k <= JH_RY_N) { pDraw->AddCircleFilled(S, R, Fill); pDraw->AddCircle(S, R, Dk, 0, 1.5f); pWord = "swing y"; }
                        else { Diamond(R * 1.25f); pWord = "swing z"; }
                        if (bCs)        // an arrow out of the cone: drag outward to widen
                        {
                            float ax = S.x - Cs.x, ay = S.y - Cs.y; const float l = std::sqrt(ax * ax + ay * ay);
                            if (l > 4.0f) { ax /= l; ay /= l; const ImVec2 T0(S.x + ax * (R + 3), S.y + ay * (R + 3)), T1(S.x + ax * (R + 13), S.y + ay * (R + 13));
                                pDraw->AddLine(T0, T1, Col, 2.0f); pDraw->AddTriangleFilled(ImVec2(T1.x + ax * 6, T1.y + ay * 6), ImVec2(T1.x - ay * 4, T1.y + ax * 4), ImVec2(T1.x + ay * 4, T1.y - ax * 4), Col); }
                        }
                        break;
                    case JH_CENTRE:
                        pDraw->AddRectFilled(ImVec2(S.x - R, S.y - R), ImVec2(S.x + R, S.y + R), Fill); pDraw->AddRect(ImVec2(S.x - R, S.y - R), ImVec2(S.x + R, S.y + R), Dk, 0, 0, 1.5f);
                        pDraw->AddLine(ImVec2(S.x - R + 2, S.y), ImVec2(S.x + R - 2, S.y), Dk, 1.5f); pDraw->AddLine(ImVec2(S.x, S.y - R + 2), ImVec2(S.x, S.y + R - 2), Dk, 1.5f);
                        pWord = "cone centre"; break;
                    case JH_TW_LO: case JH_TW_HI:
                    {   // a triangle pointing away from the other end (along the arc, out of the range)
                        ImVec2 O; const bool bO = ProjectView(HandlePoint(K, L, k == JH_TW_LO ? JH_TW_HI : JH_TW_LO), Min, Size, O);
                        float ax = bO ? S.x - O.x : 1.0f, ay = bO ? S.y - O.y : 0.0f; const float l = std::max(std::sqrt(ax * ax + ay * ay), 1e-3f); ax /= l; ay /= l;
                        const float r = R * 1.4f;
                        const ImVec2 A(S.x + ax * r, S.y + ay * r), B(S.x - ax * r * 0.6f - ay * r, S.y - ay * r * 0.6f + ax * r), C(S.x - ax * r * 0.6f + ay * r, S.y - ay * r * 0.6f - ax * r);
                        pDraw->AddTriangleFilled(A, B, C, Fill); pDraw->AddTriangle(A, B, C, Dk, 1.5f);
                        pWord = k == JH_TW_LO ? "twist -" : "twist +"; break;
                    }
                    case JH_ROLL:
                    {   // a dark blue ring around the centre handle (its orbit) and the knob on it: drag round to turn the cone about its centre
                        for (int t = 0; t < 32; ++t)
                        {
                            const float a0 = t * 6.2831853f / 32, a1 = (t + 1) * 6.2831853f / 32, r = RollRing(L);
                            ImVec2 Q0, Q1;
                            if (ProjectView(ConePoint(K, L.m_SwingCy + r * std::cos(a0), L.m_SwingCz + r * std::sin(a0)), Min, Size, Q0) && ProjectView(ConePoint(K, L.m_SwingCy + r * std::cos(a1), L.m_SwingCz + r * std::sin(a1)), Min, Size, Q1))
                                pDraw->AddLine(Q0, Q1, Col, bHot ? 3.0f : 2.0f);
                        }
                        pDraw->AddCircleFilled(S, R * 0.8f, Fill); pDraw->AddCircle(S, R * 0.8f, Dk, 0, 1.5f);
                        pWord = "rotate"; break;
                    }
                    case JH_H_MIN: case JH_H_MAX:
                        pDraw->AddRectFilled(ImVec2(S.x - R * 0.5f, S.y - R * 1.4f), ImVec2(S.x + R * 0.5f, S.y + R * 1.4f), Fill); pDraw->AddRect(ImVec2(S.x - R * 0.5f, S.y - R * 1.4f), ImVec2(S.x + R * 0.5f, S.y + R * 1.4f), Dk, 0, 0, 1.5f);
                        pWord = k == JH_H_MIN ? "hinge min" : "hinge max"; break;
                    default:
                        Diamond(R * 1.3f); break;       // (the relaxed arrow is named at its head already)
                    }
                    if (pWord && !bHot && m_CProps.m_Test.m_bShowLabels) pDraw->AddText(ImVec2(S.x + 9, S.y + 4), Col, pWord);
                    if (bHot && m_JDrag < 0) Text(ImVec2(S.x + 10, S.y - 18), IM_COL32(255, 255, 255, 255), std::format("{}{}", JHName(k), k <= JH_RZ_N ? " (Shift: both)" : ""));
                }

            // the handle drag: preview while held, Esc cancels, release commits one JointSet
            if (m_JDrag >= 0)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { m_JDrag = -1; m_JDragTip.clear(); m_JointMsg = "drag cancelled: nothing changed"; }
                else if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    DragHandle(JointCtx(b, m_JDragStart, Local), Min, Size, Mouse);
                    Text(ImVec2(Mouse.x + 16, Mouse.y + 12), IM_COL32(255, 255, 255, 255), m_JDragTip + (bSym ? std::format("\nalso {} (mirrored)", m_JNames[Other]) : ""));
                }
                else
                {
                    float q0[2], q1[2];
                    const int n = HandleParams(m_JDragStart, m_JDrag, false, q0); HandleParams(m_JPreview, m_JDrag, false, q1);
                    // the rotate ring turns the frame (its parameter is the turn from the drag's start, always 0 at rest): changed = the frame moved
                    const auto& Fp = m_JPreview.m_Frame; const auto& Fs = m_JDragStart.m_Frame;
                    const bool bRoll = m_JDrag == JH_ROLL && std::abs(Fp.m_X * Fs.m_X + Fp.m_Y * Fs.m_Y + Fp.m_Z * Fs.m_Z + Fp.m_W * Fs.m_W) < 1.0f - 1e-7f;
                    const bool bChanged = bRoll || (m_JDrag != JH_ROLL && (std::abs(q1[0] - q0[0]) > 1e-5f || (n == 2 && std::abs(q1[1] - q0[1]) > 1e-5f) || (m_JDragShift && std::abs(m_JPreview.m_SwingRz - m_JDragStart.m_SwingRz) > 1e-5f)));
                    m_JDrag = -1;
                    if (bChanged) CommitJointLimit(m_JNames[b], JointSetArgs(m_JPreview) + (bRoll ? std::format(" -Frame \"{} {} {} {}\"", Fp.m_X, Fp.m_Y, Fp.m_Z, Fp.m_W) : std::string()), bSym);
                }
            }

            // the asymmetric pair: never overwritten without a choice
            if (m_bJAsymPopup) ImGui::OpenPopup("Asymmetric pair##joints");
            if (ImGui::BeginPopupModal("Asymmetric pair##joints", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                if (!m_bJAsymPopup) ImGui::CloseCurrentPopup();         // answered elsewhere (the JointsView command): the modal must not stay and block the view
                ImGui::TextWrapped("%s", m_JAsymMsg.c_str());
                if (ImGui::Button("Overwrite the other side")) { ResolveAsym(0); ImGui::CloseCurrentPopup(); }
                if (!m_JAsymArgs.empty()) { ImGui::SameLine(); if (ImGui::Button("This side only")) { ResolveAsym(1); ImGui::CloseCurrentPopup(); } }
                ImGui::SameLine(); if (ImGui::Button("Cancel")) { ResolveAsym(2); ImGui::CloseCurrentPopup(); }
                ImGui::EndPopup();
            }

            {   // the label: what is allowed, where it came from, its state
                ImVec2 S;
                if (ProjectView(K.P0, Min, Size, S))
                {
                    const auto Tag = JointTag(b, Eval);
                    auto Txt = std::format("{}  {}{}\n{}{}", m_JNames[b], xskeleton_joints::Describe(L), Tag.empty() ? "" : "  [" + Tag + "]", m_JointRes.m_Source[b]
                                          , Eval.m_bInside ? "" : std::format("  - outside by {:.1f} deg", Eval.m_Excess * 57.29578f));
                    if (m_bJInclude && m_bJIncludeValid && m_JIncludeBone == b)
                        Txt += std::format("\nInclude: {}{}", xskeleton_joints::Describe(m_JIncludeProposal)
                                          , m_JIncludeRep.m_nOffModel ? "\nthis pose needs another axis: 'Make it a ball' in the panel" : "");
                    if (m_CProps.m_Test.m_bShowLabels) Text(ImVec2(S.x + 10, S.y + 10), IM_COL32(255, 255, 255, 240), Txt);
                }
            }

            }   // (bLimits)
            // the test pull: the handle at the end of the selected bone (its first child); a held pull keeps its handle where it is (the hand), so
            // selecting the joint at its stop to fix it does not move the handle away (Tomas 2026-11-28)
            if (m_bPullHeld && !m_bPulling)      // a joint outside the held pull's chain selected: the pull is let go (its handle was left on the other arm)
            {
                bool bIn = b == m_PullEff;
                for (int k = 0, a = m_PullBone; k < 3 && a >= 0 && !bIn; ++k, a = m_JParents[a]) bIn = a == b;
                if (!bIn) { m_bPullHeld = m_bPullResolve = false; m_PullNote.clear(); m_AtLimit.clear(); }
            }
            const int c = (m_bPullHeld && m_PullEff >= 0) ? m_PullEff : FirstChild(b);
            m_PullEff = c;
            if (c < 0 || m_JCheckT >= 0) return;
            ImVec2 Hs;
            if (!ProjectView(m_Scaled[c].m_Position, Min, Size, Hs)) return;
            m_bPullHover = !m_bPulling && m_JHandleHover < 0 && m_JDrag < 0 && handles::Near(Mouse, Hs);
            m_HandleScreen = Hs;
            handles::Draw(*pDraw, Hs, handles::kind::pull, m_bPullHover, m_bPulling);       // the same handle as the animation editor's Pose tool
            pDraw->AddCircle(Hs, 15.0f, IM_COL32(0, 0, 0, 170), 0, 5.0f); pDraw->AddCircle(Hs, 15.0f, IM_COL32(255, 150, 40, 255), 0, 3.0f);      // (a ring around it: easy to find - Tomas 2026-11-28)
            for (int q = 0; q < 4; ++q) { const float a = q * 1.5707963f; const ImVec2 D(std::cos(a), std::sin(a)); pDraw->AddLine(ImVec2(Hs.x + D.x * 18, Hs.y + D.y * 18), ImVec2(Hs.x + D.x * 25, Hs.y + D.y * 25), IM_COL32(255, 150, 40, 255), 3.0f); }
            if (m_CProps.m_Test.m_bShowLabels) { const char* pT = "pull"; pDraw->AddText(ImVec2(Hs.x + 42, Hs.y - 16), IM_COL32(255, 170, 60, 255), pT); }

            // the twist ring around the pull handle (magenta): drag it round to twist the hand about the limb; double-click: no twist
            {
                constexpr float TR = 34.0f;
                const float dx = Mouse.x - Hs.x, dy = Mouse.y - Hs.y, d = std::sqrt(dx * dx + dy * dy);
                m_bTwistHover = !m_bPulling && !m_bTwisting && !m_bPullHover && m_JHandleHover < 0 && m_JDrag < 0 && std::abs(d - TR) < 6.0f;
                const int   pe = m_JParents[c];
                const auto  Cam = m_Scene.m_View.getPosition();
                const float Facing = pe >= 0 && (m_Scaled[c].m_Position - m_Scaled[pe].m_Position).Dot(Cam - m_Scaled[c].m_Position) > 0 ? -1.0f : 1.0f;     // (the limb toward the camera: a twist turns the other way on screen)
                const bool  bHot = m_bTwistHover || m_bTwisting;
                const ImU32 Mg = IM_COL32(230, 110, 255, 255);
                pDraw->AddCircle(Hs, TR, IM_COL32(0, 0, 0, 170), 0, 5.0f); pDraw->AddCircle(Hs, TR, Mg, 0, bHot ? 3.5f : 2.0f);
                const float A = -1.5707963f + m_PullTwist * Facing;       // the knob: the twist asked for (0 at the top)
                const ImVec2 Kn(Hs.x + std::cos(A) * TR, Hs.y + std::sin(A) * TR);
                pDraw->AddCircleFilled(Kn, bHot ? 7.0f : 5.5f, Mg); pDraw->AddCircle(Kn, bHot ? 7.0f : 5.5f, IM_COL32(20, 20, 20, 255), 0, 1.5f);
                if (m_CProps.m_Test.m_bShowLabels) pDraw->AddText(ImVec2(Hs.x + 42, Hs.y + 2), Mg, std::abs(m_PullTwist) > 1e-4f ? std::format("twist {:.0f} deg", m_PullTwist * 57.29578f).c_str() : "twist");
                if (m_bTwistHover) Text(ImVec2(Mouse.x + 14, Mouse.y + 12), IM_COL32(255, 255, 255, 255), "drag round: twist the hand about the limb\ndouble-click: no twist");
                if (m_bTwistHover && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_bPullHeld) { m_PullTwist = 0; m_bPullRot = false; m_bTwisting = false; SolvePull(Scale); }
                if (m_bTwisting)
                {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                    {
                        const float a = std::atan2(dy, dx);
                        float da = a - m_TwistLastA; if (da > 3.14159265f) da -= 6.2831853f; else if (da < -3.14159265f) da += 6.2831853f;
                        m_TwistLastA = a;
                        m_PullTwist = std::clamp(m_PullTwist + da * Facing, -3.054326f, 3.054326f); m_bPullRot = false;      // (the ring: a twist about the limb again, not the gizmo's rotation)      // (+-175 deg: past 180 the same rotation is the other way round - the target flipped sides)
                        if (std::abs(da) > 1e-5f) SolvePull(Scale);
                    }
                    else { m_bTwisting = false; m_Ik.Setup(m_JParents, m_JointRes.m_Limits); }
                }
            }

            // the elbow/knee handle (lime): the pulled bone's joint - drag it and the limb swings about its line, the hand held; double-click: no swivel
            {
                const int e = m_bPullHeld ? m_PullBone : b;
                ImVec2 Es;
                if (e >= 0 && m_JParents[e] >= 0 && e < int(m_Scaled.size()) && ProjectView(m_Scaled[e].m_Position, Min, Size, Es))
                {
                    const ImU32 Lm = IM_COL32(170, 255, 60, 255);
                    const float dx = Mouse.x - Es.x, dy = Mouse.y - Es.y;
                    m_bSwivelHover = !m_bPulling && !m_bTwisting && !m_bSwiveling && !m_bPullHover && !m_bTwistHover && m_JHandleHover < 0 && m_JDrag < 0 && dx * dx + dy * dy < 100.0f;
                    const bool bHot = m_bSwivelHover || m_bSwiveling;
                    const float R = bHot ? 9.0f : 7.0f;
                    pDraw->AddCircle(Es, R, IM_COL32(0, 0, 0, 170), 0, 5.0f); pDraw->AddCircle(Es, R, Lm, 0, 2.5f);
                    for (const float s : { -1.0f, 1.0f })      // two small arcs: it swings
                        pDraw->PathArcTo(Es, R + 5, s > 0 ? 0.3f : 3.44f, s > 0 ? 1.3f : 4.44f, 8), pDraw->PathStroke(Lm, 0, 2.0f);
                    if (m_CProps.m_Test.m_bShowLabels) pDraw->AddText(ImVec2(Es.x + R + 6, Es.y - 7), Lm, "swivel");
                    if (m_bSwivelHover) Text(ImVec2(Mouse.x + 14, Mouse.y + 12), IM_COL32(255, 255, 255, 255), "drag: swing the elbow/knee about the limb, the hand held\ndouble-click: no swivel");
                    if (m_bSwivelHover && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && m_bSwivel) { m_bSwivel = m_bSwiveling = false; SolvePull(Scale); }
                    ImVec2 Gs;
                    if (m_bSwivel && ProjectView(m_SwivelTargetView, Min, Size, Gs))
                    {
                        pDraw->AddCircle(Gs, 6.0f, IM_COL32(170, 255, 60, 160), 0, 2.0f);
                        for (int k = 0; k < 8; ++k) if ((k & 1) == 0) pDraw->AddLine(ImVec2(Es.x + (Gs.x - Es.x) * k / 8, Es.y + (Gs.y - Es.y) * k / 8), ImVec2(Es.x + (Gs.x - Es.x) * (k + 1) / 8, Es.y + (Gs.y - Es.y) * (k + 1) / 8), IM_COL32(170, 255, 60, 160), 1.5f);
                    }
                }
                if (m_bSwiveling)
                {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                    {
                        const auto Cam = m_Scene.m_View.getPosition();
                        const auto Dir = m_Scene.m_View.RayFromScreen(Mouse.x, Mouse.y);
                        const auto Nn  = (m_SwivelPlane - Cam).NormalizeSafeCopy();
                        const float Den = Dir.Dot(Nn);
                        if (std::abs(Den) > 1e-6f) { m_SwivelTargetView = Cam + Dir * ((m_SwivelPlane - Cam).Dot(Nn) / Den); SolvePull(Scale); }
                    }
                    else { m_bSwiveling = false; m_Ik.Setup(m_JParents, m_JointRes.m_Limits); }
                }
            }

            if (m_PullAxis > 0 && (m_bPulling || m_bPullHeld))
            {   // the axis the pull is held to, in its colour (x red, y green, z blue)
                const xmath::fvec3 A(m_PullAxis == 1 ? 1.0f : 0.0f, m_PullAxis == 2 ? 1.0f : 0.0f, m_PullAxis == 3 ? 1.0f : 0.0f);
                const ImU32 Ac = m_PullAxis == 1 ? IM_COL32(255, 80, 80, 230) : m_PullAxis == 2 ? IM_COL32(110, 230, 110, 230) : IM_COL32(90, 150, 255, 230);
                ImVec2 a0, a1;
                if (ProjectView(m_PullPlane - A * 0.6f, Min, Size, a0) && ProjectView(m_PullPlane + A * 0.6f, Min, Size, a1)) { pDraw->AddLine(a0, a1, IM_COL32(0, 0, 0, 160), 4.0f); pDraw->AddLine(a0, a1, Ac, 2.0f); }
            }
            if (m_bPulling)
            {
                if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    // the mouse on the plane through the handle, facing the camera
                    const auto Cam = m_Scene.m_View.getPosition();
                    const auto Dir = m_Scene.m_View.RayFromScreen(Mouse.x, Mouse.y);
                    const auto N   = (m_PullPlane - Cam).NormalizeSafeCopy();
                    const float Den = Dir.Dot(N);
                    if (std::abs(Den) > 1e-6f) m_PullTargetView = Cam + Dir * ((m_PullPlane - Cam).Dot(N) / Den);
                    if (m_PullAxis > 0)
                    {   // the point of the axis line (through where the drag started) closest to the mouse ray
                        const xmath::fvec3 A(m_PullAxis == 1 ? 1.0f : 0.0f, m_PullAxis == 2 ? 1.0f : 0.0f, m_PullAxis == 3 ? 1.0f : 0.0f);
                        const auto W0 = m_PullPlane - Cam; const float b = A.Dot(Dir), d = A.Dot(W0), e = Dir.Dot(W0), Dn = 1.0f - b * b;
                        if (Dn > 1e-5f) m_PullTargetView = m_PullPlane + A * ((b * e - d) / Dn);
                    }
                    SolvePull(Scale);       // (the model-space request, the solve, the note and the joints at a limit)
                }
                else { m_bPulling = false; m_Ik.Setup(m_JParents, m_JointRes.m_Limits); m_bPullHeld = true; }     // the request stays (the ghost, the gap): edit a limit and it solves again
            }
            else if (m_bPullResolve && m_bPullHeld && m_bTestPose) { m_bPullResolve = false; SolvePull(Scale); }      // a limit changed: the same request again
            if (m_bTestPose && !m_PullNote.empty())
            {
                ImVec2 G;
                if (ProjectView(m_PullTargetView, Min, Size, G))
                {
                    pDraw->AddCircle(G, 9.0f, IM_COL32(255, 255, 255, 200), 0, 2.0f);                // the target asked for (a ghost)
                    if (m_PullRep.m_Status != ik_status::REACHED) pDraw->AddLine(Hs, G, IM_COL32(255, 80, 60, 220), 1.5f);   // the gap
                    const bool bOnHandle = (G.x - Hs.x) * (G.x - Hs.x) + (G.y - Hs.y) * (G.y - Hs.y) < 60.0f * 60.0f;      // (below the twist ring, never over its words)
                    if (m_CProps.m_Test.m_bShowLabels) Text(bOnHandle ? ImVec2(Hs.x - 40, Hs.y + 42) : ImVec2(G.x + 12, G.y - 8), m_PullRep.m_Status == ik_status::REACHED ? IM_COL32(150, 255, 150, 255) : IM_COL32(255, 160, 140, 255), m_PullNote);
                }
            }
        }

        std::string JointCommand(const std::string& Cmd) noexcept
        {
            m_JointMsg = m_Undo.Query(Cmd);
            m_JointKey.clear();
            return m_JointMsg;
        }

        // The PreviewSkin under the bones: each bone's model-space change from rest (the test pose, or none) carried onto the skin's own
        // skeleton by bone name (skin_under::PoseFrom), in the view's scale. ponytail: the skin is picked by hand (PreviewSkin); the skin a
        // skeleton was generated by could be found and offered
        bool RenderSkinUnder(const xskeleton::skeleton& Skel, const ImVec2& Min, const ImVec2& Avail, float Scale) noexcept      // -> drawn (it drew the ground too)
        {
            const auto* pDescS = Desc();
            const auto  Want   = !m_Settings.m_PreviewSkin.empty() ? m_Settings.m_PreviewSkin.m_Instance : pDescS ? pDescS->m_PreviewSkin.m_Instance : xresource::instance_guid{};     // (the view's choice, else the skeleton's remembered one)
            if (Want.m_Value != m_SkinRef.m_Instance.m_Value)
            {
                xresource::g_Mgr.ReleaseRef(m_SkinRef); xresource::g_Mgr.ReleaseRef(m_SkinSkelRef);
                m_SkinRef = {}; m_SkinRef.m_Instance = Want; m_SkinSkelRef = {};
            }
            if (!m_Settings.m_bShowSkin || m_SkinRef.empty() || !m_SkinUnder.Ready(m_pDevice)) return false;
            auto* pSkin = xresource::g_Mgr.getResource(m_SkinRef); if (!pSkin) return false;
            if (m_SkinSkelRef.empty()) { m_SkinSkelRef = {}; m_SkinSkelRef.m_Instance = pSkin->getSkeletonRef().m_Instance; }
            auto* pSkinSkel = xresource::g_Mgr.getResource(m_SkinSkelRef); if (!pSkinSkel) return false;
            xgpu::tools::editors::ComputeRestBoneWorlds(Skel, m_SkinRest);
            const std::size_t n = m_SkinRest.size();
            if (m_RestP.size() != n || m_CurP.size() != n || m_RestR.size() != n || m_CurR.size() != n) return false;
            m_SrcWorlds.resize(n);
            for (std::size_t i = 0; i < n; ++i)
            {
                const auto Q = (m_CurR[i] * m_RestR[i].ConjugateCopy()).NormalizeCopy();
                const auto T = m_CurP[i] - Q * m_RestP[i];
                m_SrcWorlds[i] = xmath::fmat4(xmath::fvec3(1, 1, 1), Q, T) * m_SkinRest[i];
            }
            m_SkinUnder.PoseFrom(Skel, m_SrcWorlds, *pSkinSkel, m_SkinWorlds);
            const auto S = xmath::fmat4(xmath::fvec3(Scale, Scale, Scale), xmath::fquat::fromIdentity(), xmath::fvec3(0, 0, 0));
            for (auto& W : m_SkinWorlds) W = S * W;
            m_SkinUnder.RenderCam(*pSkin, *pSkinSkel, m_SkinWorlds, m_Scene.m_View, m_ShadowCenter, m_ShadowRadius, Min, Avail, m_bOpen);      // (its shadow fits the pose too)
            return true;
        }

        // Each PreviewSkin bone (as last drawn) against the skeleton bone of the same name as drawn: the skin must sit on the bones
        std::string SkinCheck() noexcept
        {
            auto* pSkel = Skeleton(); auto* pSkinSkel = m_SkinSkelRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_SkinSkelRef);
            if (!pSkel || !pSkinSkel || m_SkinWorlds.empty()) return "SkinCheck: no PreviewSkin drawn yet";
            std::unordered_map<std::uint32_t, int> Mine;
            const auto Names = pSkel->getBoneNames();
            for (int i = 0; i < int(Names.size()) && i < int(m_Scaled.size()); ++i) Mine[Names[std::size_t(i)].m_NameHash] = i;
            const auto SkinNames = pSkinSkel->getBoneNames();
            const float S = std::max(ViewScale(), 1e-6f);
            int n = 0, Worst = -1; double Sum = 0, Max = 0;
            for (int k = 0; k < int(SkinNames.size()) && k < int(m_SkinWorlds.size()); ++k)
            {
                const auto It = Mine.find(SkinNames[std::size_t(k)].m_NameHash); if (It == Mine.end()) continue;
                const double D = (m_SkinWorlds[std::size_t(k)].ExtractPosition() - m_Scaled[std::size_t(It->second)].m_Position).Length() / S * 100.0;
                ++n; Sum += D; if (D > Max) { Max = D; Worst = It->second; }
            }
            const auto Nm = [&](int i) { auto I = m_Names.find(Names[std::size_t(i)].m_NameHash); return I == m_Names.end() ? std::to_string(i) : I->second; };
            return n ? std::format("SkinCheck: {} bones matched; worst {:.2f} cm ({}), mean {:.2f} cm", n, Max, Worst >= 0 ? Nm(Worst) : "-", Sum / n) : "SkinCheck: no bone of the skin matches a bone here by name";
        }

        // limits are measured from the rest (frozen) pose; leaving puts the view's pose back and drops the test (nothing of it was ever saved)
        void EnterJoints() noexcept { if (!m_bPoseSaved) { m_PoseBeforeJoints = m_Settings.m_Pose; m_bPoseSaved = true; } m_Settings.m_Pose = pose_mode::FROZEN; }
        void LeaveJoints() noexcept
        {
            m_bTestPose = m_bPulling = m_bJInclude = m_bJFramePending = m_bPullHeld = m_bPullResolve = false; m_JCheckT = -1; m_PullNote.clear(); m_AtLimit.clear();
            if (m_bPoseSaved) { m_Settings.m_Pose = m_PoseBeforeJoints; m_bPoseSaved = false; }
        }

        //----------------------------------------------------------------------------------------
        // The Constraints panel through the shared inspector (properties, the editor's theme): Sync fills m_CProps, the inspector draws it,
        // Apply turns what changed and the buttons pressed into the same commands as before..
        //----------------------------------------------------------------------------------------
        //----------------------------------------------------------------------------------------
        // Edit modes (R197, Tomas 2026-11-30): Bones / Constraints / IK on the bar under the toolbar. The mode, never a visible tab, decides what the
        // view draws (Constraints: the limits and the pull; IK: the limbs coloured and the pull) and what the left panel adds (the test pose).
        //----------------------------------------------------------------------------------------
        static constexpr int edit_bones_v = 0, edit_constraints_v = 1, edit_ik_v = 2;
        static constexpr std::array<const char*, 3> edit_modes_v{ "Bones", "Joint Limits", "IK" };
        static constexpr std::array<const char*, 3> edit_help_v{ "The bones themselves: names, kinds, sockets, LOD, layers (the Bone Hierarchy and Description)"
                                                               , "The joint limits: the selected bone's limit drawn on it (drag its handles); pull a bone to test them (Test pose, left)"
                                                               , "The IK limbs: each limb coloured in the view and named in the Bone Hierarchy's IK column (right-click a bone: IK); pull a bone to see them work (Test pose, left); no joint limits drawn" };
        std::span<const char* const> EditModes()    const noexcept override { return edit_modes_v; }
        std::span<const char* const> EditModeHelp() const noexcept override { return edit_help_v; }
        void OnEditMode(int, int To) noexcept override
        {
            const bool bJoints = To != edit_bones_v;
            if (bJoints != m_bJointsMode) { m_bJointsMode = bJoints; if (bJoints) EnterJoints(); else LeaveJoints(); }
        }
        void RenderSkeletonView() noexcept
        {
            m_SettingsInspector.Show();
            if (m_EditMode == edit_bones_v || !UpdateJoints()) return;
            SyncTest(m_CProps.m_Test);
            m_TestInspector.Show();
            ApplyTest(m_CProps.m_Test);
        }

        // The test pose's properties (pull, feet planted, pins), shared by the Constraints and IK tabs (R194 sibling parity): one state, two views
        void SyncTest(cp_test& T) noexcept
        {
            T.m_bFeetPlanted = FeetPlanted();      // (the feet pinned: unpinning a foot by hand unticks it)
            T.m_DragAlong = static_cast<cp_drag>(m_PullAxis); T.m_PinMode = static_cast<cp_pin>(m_PinMode);      // (was inside the comment above: a second view of the test would have fought over them)
            T.m_Result = !m_bTestPose ? std::string("(no test pose: drag the orange handle)") : m_PullNote.empty() ? std::string("test pose, not saved") : m_PullNote + (m_bPullHeld ? "  (held: change a limit and it solves again)" : "");
            T.m_Pins.resize(m_Pins.size());
            for (std::size_t i = 0; i < m_Pins.size(); ++i) { static constexpr const char* M[] = { "", "position", "rotation", "position and rotation" }; auto& R = T.m_Pins[i]; R.m_Label = m_JNames[std::size_t(m_Pins[i].m_Bone)]; R.m_Detail = M[m_Pins[i].m_Mode & 3]; R.m_Bone = m_Pins[i].m_Bone; R.m_bHasB = true; R.m_BLabel = "Remove pin"; }
            T.m_AtStop.resize(m_bTestPose ? m_AtLimit.size() : 0);
            for (std::size_t i = 0; i < T.m_AtStop.size(); ++i) { auto& R = T.m_AtStop[i]; R.m_Label = m_JNames[std::size_t(m_AtLimit[i].first)]; R.m_Detail = m_AtLimit[i].second; R.m_Bone = m_AtLimit[i].first; R.m_bHasB = false; }
        }
        void ApplyTest(cp_test& T) noexcept
        {
            if (T.m_bFeetPlanted != FeetPlanted()) m_JointMsg = SetPlantFeet(T.m_bFeetPlanted);
            m_PullAxis = int(T.m_DragAlong); m_PinMode = int(T.m_PinMode);
            if (std::exchange(T.m_bPin, false))
            {
                const int bs = SelectedJoint();
                m_JointMsg = std::any_of(m_Pins.begin(), m_Pins.end(), [&](const pull_pin& X) { return X.m_Bone == bs; }) ? UnpinBone(bs) : PinBone(bs, m_PinMode);
            }
            if (std::exchange(T.m_bClearPins, false)) m_JointMsg = UnpinBone(-1);
            if (std::exchange(T.m_bReset, false)) { m_PullTwist = 0; m_bPullRot = false; m_bSwivel = false; m_bTestPose = m_bPullHeld = m_bPullResolve = false; m_PullNote.clear(); m_AtLimit.clear(); }
            for (auto* pList : { &T.m_Pins, &T.m_AtStop }) for (auto& R : *pList) if (std::exchange(R.m_bA, false) && R.m_Bone >= 0) Select(R.m_Bone, false, false);
            for (auto& R : T.m_Pins) if (std::exchange(R.m_bB, false) && R.m_Bone >= 0) { m_JointMsg = UnpinBone(R.m_Bone); break; }
        }
        // The saved tests (goals): the skeleton's data, so on the right - the IK tab and the Joint Limits panel show this one list (Tomas 2026-11-30)
        void SyncSaved(cp_poses& P) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return;
            if (!pDesc->m_PoseChecks.empty() && (m_bChecksStale || m_CheckJointState != xskeleton_joints::JointState(*pDesc))) RunChecks();
            int nPass = 0; for (const auto& Rz : m_CheckRes) nPass += Rz.m_bPass;
            P.m_Summary = pDesc->m_PoseChecks.empty() ? std::string("none: + adds one (pull a bone first: the pull is its first pose)") : std::format("{} of {} pass", nPass, pDesc->m_PoseChecks.size());
            P.m_Tests.resize(pDesc->m_PoseChecks.size());
            for (std::size_t i = 0; i < P.m_Tests.size(); ++i)
            {
                const auto& C = pDesc->m_PoseChecks[i]; const auto* pR = i < m_CheckRes.size() ? &m_CheckRes[i] : nullptr;
                auto& T = P.m_Tests[i];
                T.m_Name = C.m_Name; T.m_Index = int(i);
                T.m_Passed = !pR ? std::string("-") : (pR->m_bPass ? "PASSED: " : "FAILED: ") + pR->m_Note;
                const auto Poses = C.Poses();
                T.m_Poses.resize(Poses.size());
                for (std::size_t k = 0; k < Poses.size(); ++k)
                {
                    auto& R = T.m_Poses[k]; const auto& Q = Poses[k];
                    R.m_Test = int(i); R.m_Index = int(k);
                    R.m_Label = std::format("{}. {} to ({:.2f} {:.2f} {:.2f}){}", k + 1, Q.m_BoneName, Q.m_Target.m_X, Q.m_Target.m_Y, Q.m_Target.m_Z, std::abs(Q.m_Twist) > 0.05f ? std::format(", twist {:.0f} deg", Q.m_Twist) : std::string());
                    R.m_Result = !pR ? std::string("-") : k < pR->m_Poses.size() ? (pR->m_Poses[k].first ? "reached: " : "MISSED: ") + pR->m_Poses[k].second : std::string("not run (an earlier pose missed)");
                }
            }
        }
        void ApplySaved(cp_poses& P) noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc) return;
            {   // the Tests array edited in the inspector (Tomas 2026-11-30: + adds, the trashcan deletes): a row without an index is new; an index
                // missing from the rows was deleted
                const int n = int(pDesc->m_PoseChecks.size());
                std::vector<bool> Kept(std::size_t(n), false); bool bNew = false;
                for (const auto& T : P.m_Tests) { if (T.m_Index >= 0 && T.m_Index < n) Kept[std::size_t(T.m_Index)] = true; else bNew = true; }
                for (int i = 0; i < n; ++i) if (!Kept[std::size_t(i)]) { m_JointMsg = DeleteCheck(pDesc->m_PoseChecks[std::size_t(i)].m_Name); return; }
                if (bNew) { m_JointMsg = SaveCheck(""); return; }
            }
            if (std::exchange(P.m_bRunAll, false)) m_JointMsg = RunAllChecks();
            if (std::exchange(P.m_bNext, false)) m_JointMsg = NextCheck();
            for (auto& T : P.m_Tests)
            {
                if (T.m_Index < 0 || T.m_Index >= int(pDesc->m_PoseChecks.size())) continue;
                const std::string Name = pDesc->m_PoseChecks[std::size_t(T.m_Index)].m_Name;
                if (std::exchange(T.m_bShow, false)) { ApplyCheck(pDesc->m_PoseChecks[std::size_t(T.m_Index)]); m_NextCheck = T.m_Index + 1; m_JointMsg = "showing test " + Name; }
                {   // the Poses array edited in the inspector: a row without an index is new (+), an index missing from the rows was deleted
                    const int n = int(pDesc->m_PoseChecks[std::size_t(T.m_Index)].Poses().size());
                    std::vector<bool> Kept(std::size_t(n), false); bool bNew = false;
                    for (const auto& R : T.m_Poses) { if (R.m_Index >= 0 && R.m_Index < n) Kept[std::size_t(R.m_Index)] = true; else bNew = true; }
                    for (int k = 0; k < n; ++k) if (!Kept[std::size_t(k)]) { m_JointMsg = EditPose(Name, k + 1, 2); return; }
                    if (bNew) { m_JointMsg = EditPose(Name, 0, 0); return; }
                }
                for (auto& R : T.m_Poses) if (std::exchange(R.m_bSave, false)) { m_JointMsg = EditPose(Name, R.m_Index + 1, 1); return; }
            }
        }
        // Run all: every saved test now -> "n of m pass"; Next: the next one shown (round the list) -> "i/m name: PASS|FAIL note"
        std::string RunAllChecks() noexcept
        {
            RunChecks();
            int nPass = 0; for (const auto& Rz : m_CheckRes) nPass += Rz.m_bPass;
            return m_CheckRes.empty() ? std::string("Run all: no saved test") : std::format("Run all: {} of {} pass", nPass, m_CheckRes.size());
        }
        std::string NextCheck() noexcept
        {
            auto* pDesc = Desc();
            if (!pDesc || pDesc->m_PoseChecks.empty()) return "Next: no saved test";
            const int n = int(pDesc->m_PoseChecks.size()), i = ((m_NextCheck % n) + n) % n;
            m_NextCheck = i + 1;
            const auto Ck = pDesc->m_PoseChecks[std::size_t(i)];
            check_result Rz;
            if (Ck.Poses().empty()) return std::format("Next {}/{} {}: no poses yet", i + 1, n, Ck.m_Name);
            if (!ApplyCheck(Ck, &Rz)) return std::format("Next {}/{} {}: its bones are gone", i + 1, n, Ck.m_Name);
            return std::format("Next {}/{} {}: {} {}", i + 1, n, Ck.m_Name, Rz.m_bPass ? "PASS" : "FAIL", Rz.m_Note);
        }

        // The IK tab (R191): the descriptor's limbs shown as properties; an edit or Try your best becomes one SetLimbs command
        static std::string LimbsText(const std::vector<xskeleton_desc::limb>& L) noexcept
        {
            std::string T;
            for (const auto& E : L)
            {
                const char* pUse = "Plant"; for (const auto& I : xskeleton_desc::limb_use_v) if (I.m_Value == std::uint32_t(E.m_Use)) pUse = I.m_pName;
                T += std::format("{}{}|{}|{}|{}", T.empty() ? "" : "\n", E.m_Name, E.m_Start, E.m_End, pUse);
            }
            return T;
        }
        std::string SetLimbs(xskeleton_desc::limb_setup S, const std::string& Body, const std::vector<xskeleton_desc::limb>& L, const std::string& From) noexcept { return m_Undo.Execute(SetLimbsCmd(S, Body, L, From)); }
        static std::string SetLimbsCmd(xskeleton_desc::limb_setup S, const std::string& Body, const std::vector<xskeleton_desc::limb>& L, const std::string& From) noexcept
        {
            return (std::format("SetLimbs -Setup {} -Body {} -Limbs {} -From {}", S == xskeleton_desc::limb_setup::CUSTOM ? "Custom" : "Auto", xeditor::Quote(Body), xeditor::Quote(LimbsText(L)), xeditor::Quote(From)));
        }
        // What Try your best gives (R192): a humanoid by its names gets xLION IK for Humans, any other body the guess (its legs as Plant)
        struct limb_guess { std::string m_Body, m_From, m_Say; std::vector<xskeleton_desc::limb> m_Limbs; bool m_bOK = false; };
        limb_guess GuessLimbs() noexcept
        {
            limb_guess G; auto* pD = Desc();
            std::vector<std::string> Nm; std::vector<std::int32_t> Pa; xanimation::pose Rp;
            if (!pD || !JointRig(Nm, Pa, Rp)) return G;
            G.m_bOK = true;
            std::vector<std::string_view> Vw(Nm.begin(), Nm.end());
            // a humanoid by its names (its template, or Auto's family - R186: never a guess past a name mismatch)
            std::string Chosen; for (const auto& I : xskeleton_desc::skeleton_template_v) if (I.m_Value == std::uint32_t(pD->m_Template) && pD->m_Template != xskeleton_desc::skeleton_template::AUTO && pD->m_Template != xskeleton_desc::skeleton_template::NONE) Chosen = I.m_pName;
            if (const auto Ready = xanimation::ReadinessOf(xanimation::skeleton_view{ Pa }, Vw, Rp, Chosen); Ready.m_bBody && Ready.m_Family.m_Family != "Generic" && pD->m_Template != xskeleton_desc::skeleton_template::NONE)
            {
                const auto M = xanimation::MapHumanoid(xanimation::skeleton_view{ Pa }, Vw, Rp);
                for (const auto& H : xanimation::humans_ik_v1_v) if (M.has(H.m_Start) && M.has(H.m_End))
                    G.m_Limbs.push_back({ .m_Name = H.m_pName, .m_Start = Nm[std::size_t(M.bone(H.m_Start))], .m_End = Nm[std::size_t(M.bone(H.m_End))], .m_Use = H.m_bPlant ? xskeleton_desc::limb_use::PLANT : xskeleton_desc::limb_use::REACH });
                { xskeleton_desc::descriptor Auto; Auto.m_LimbSetup = xskeleton_desc::limb_setup::AUTO; xskeleton_joints::body_rig B; std::string Hips; for (auto& L : xskeleton_joints::UsedLimbs(Auto, xanimation::skeleton_view{ Pa }, Vw, Rp, B, Hips)) if (L.m_Use != xskeleton_desc::limb_use::PLANT) G.m_Limbs.push_back(std::move(L)); }      // (a tail, ears)
                G.m_Body = Nm[std::size_t(M.bone(xanimation::humanoid_role::HIPS))];
                G.m_From = std::format("{} ({} names)", xanimation::humans_ik_v1_name_v, Ready.m_Family.m_Family);
                G.m_Say  = std::format("xLION IK for Humans ({}): {} limbs", Ready.m_Family.m_Family, G.m_Limbs.size());
                return G;
            }
            xskeleton_desc::descriptor Auto; Auto.m_LimbSetup = xskeleton_desc::limb_setup::AUTO;
            xskeleton_joints::body_rig B; G.m_Limbs = xskeleton_joints::UsedLimbs(Auto, xanimation::skeleton_view{ Pa }, Vw, Rp, B, G.m_Body);
            const auto Many = [&](xskeleton_desc::limb_use U) { return std::ranges::count_if(G.m_Limbs, [&](const auto& L) { return L.m_Use == U; }); };
            G.m_From = "Try your best (guessed: check it)";
            G.m_Say  = std::format("guessed (not a humanoid by its names): {} legs, {}, {} ears", Many(xskeleton_desc::limb_use::PLANT), Many(xskeleton_desc::limb_use::TAIL) ? "a tail" : "no tail", Many(xskeleton_desc::limb_use::EAR));
            return G;
        }
        // Try your best (the IK tab's button and LimbsTryYourBest)
        std::string TryYourBestLimbs() noexcept
        {
            const auto G = GuessLimbs();
            if (!G.m_bOK) return "LimbsTryYourBest: compile the skeleton first";
            if (auto Err = SetLimbs(xskeleton_desc::limb_setup::CUSTOM, G.m_Body, G.m_Limbs, G.m_From); !Err.empty()) return Err;
            return G.m_Say;
        }

        // What the editor shows as the limbs now: Custom, the rows; Auto, the guess the compiler makes; and a tail and ears found where no row names one, for Play uses them
        void ShownLimbs(std::string& Body, std::vector<xskeleton_desc::limb>& Shown) noexcept
        {
            auto* pD = Desc(); Body.clear(); Shown.clear();
            if (!pD) return;
            Body = pD->m_BodyBone; Shown = pD->m_Limbs;
            std::vector<std::string> Nm; std::vector<std::int32_t> Pa; xanimation::pose Rp;
            if (!JointRig(Nm, Pa, Rp)) return;
            std::vector<std::string_view> Vw(Nm.begin(), Nm.end());
            xskeleton_joints::body_rig B; Shown = xskeleton_joints::UsedLimbs(*pD, xanimation::skeleton_view{ Pa }, Vw, Rp, B, Body);
        }

        // Per bone: what it is to IK and its colour (the Bone Hierarchy's IK column, the view's IK colours) - R195
        static std::uint32_t LimbColor(std::size_t i) noexcept
        {
            static constexpr std::uint32_t P[] = { IM_COL32(80, 200, 255, 255), IM_COL32(255, 150, 60, 255), IM_COL32(120, 230, 120, 255), IM_COL32(240, 110, 200, 255)
                                                 , IM_COL32(250, 220, 80, 255), IM_COL32(170, 140, 255, 255), IM_COL32(90, 230, 210, 255), IM_COL32(255, 110, 110, 255) };
            return P[i % std::size(P)];
        }
        void UpdateIKMap() noexcept
        {
            std::vector<std::string> Nm; std::vector<std::int32_t> Pa; xanimation::pose Rp;
            if (!JointRig(Nm, Pa, Rp)) { m_IKColors.clear(); m_IKRole.clear(); return; }
            std::string Body; std::vector<xskeleton_desc::limb> Shown; ShownLimbs(Body, Shown);
            m_IKColors.assign(Nm.size(), IM_COL32(95, 95, 95, 255)); m_IKRole.assign(Nm.size(), std::string());
            const auto Idx = [&](const std::string& N) { for (std::size_t i = 0; i < Nm.size(); ++i) if (Nm[i] == N) return int(i); return -1; };
            const auto Add = [&](int b, const std::string& What, std::uint32_t Col) { if (b < 0) return; auto& R = m_IKRole[std::size_t(b)]; R += (R.empty() ? "" : ", ") + What; m_IKColors[std::size_t(b)] = Col; };
            for (std::size_t l = 0; l < Shown.size(); ++l)
            {
                const auto& L = Shown[l]; const int s = Idx(L.m_Start), e = Idx(L.m_End); const auto Col = LimbColor(l);
                std::vector<int> C; for (int b = e; b >= 0; b = Pa[std::size_t(b)]) { C.push_back(b); if (b == s) break; }
                if (s >= 0 && e >= 0 && C.back() == s) for (std::size_t k = 1; k + 1 < C.size(); ++k) Add(C[k], L.m_Name, Col);
                Add(s, L.m_Name + ": start", Col);
                Add(e, L.m_Name + (L.m_Use == xskeleton_desc::limb_use::PLANT ? ": end (plant)" : L.m_Use == xskeleton_desc::limb_use::REACH ? ": end (reach)" : L.m_Use == xskeleton_desc::limb_use::NONE ? ": end" : ": tip"), Col);
            }
            Add(Idx(Body), "body", IM_COL32(255, 255, 255, 255));
        }

        // The IK menu of a bone (its right-click IK submenu and its IK cell in the Bone Hierarchy): one SetLimbs command, run after the table
        void IKBoneMenu(int iBone, std::string& Pending) noexcept
        {
            std::vector<std::string> Nm; std::vector<std::int32_t> Pa; xanimation::pose Rp;
            auto* pD = Desc();
            if (!pD || !JointRig(Nm, Pa, Rp) || iBone < 0 || iBone >= int(Nm.size())) { ImGui::TextDisabled("compile the skeleton first"); return; }
            std::string Body; std::vector<xskeleton_desc::limb> L; ShownLimbs(Body, L);
            const std::string& N = Nm[std::size_t(iBone)];
            const auto& F = pD->m_LimbsFrom;
            const std::string From = pD->m_LimbSetup != xskeleton_desc::limb_setup::CUSTOM ? std::string("modified from the Auto guess") : F.empty() || F.starts_with("modified from ") ? F : "modified from " + F;
            const auto Set = [&](const std::string& B, const std::vector<xskeleton_desc::limb>& V) { Pending = SetLimbsCmd(xskeleton_desc::limb_setup::CUSTOM, B, V, From); };
            const auto Under = [&](int Top, int b) { for (; b >= 0; b = Pa[std::size_t(b)]) if (b == Top) return true; return false; };
            const auto NewName = [&] { return std::format("Limb {}", L.size() + 1); };
            if (ImGui::MenuItem("Body bone", nullptr, Body == N)) Set(N, L);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("The bone that moves when the feet stay planted (usually the hips)");
            {   // A tail or an ear with one click: from this bone out to its tip, down the longest line of bones under it. The wrong one that was guessed goes, and an ear brings the one of the other side along
                using use = xskeleton_desc::limb_use; const int nB = int(Nm.size());
                const auto Tip = [&](int b) { std::vector<int> Far(Nm.size(), 0), Next(Nm.size(), -1); for (int c = nB - 1; c > 0; --c) if (const int p = Pa[std::size_t(c)]; p >= 0 && Far[std::size_t(c)] + 1 > Far[std::size_t(p)]) { Far[std::size_t(p)] = Far[std::size_t(c)] + 1; Next[std::size_t(p)] = c; } while (Next[std::size_t(b)] >= 0) b = Next[std::size_t(b)]; return b; };
                const auto Idx = [&](const std::string& S) { for (int k = 0; k < nB; ++k) if (Nm[std::size_t(k)] == S) return k; return -1; };
                const auto Row = [&](int b, use U) { return xskeleton_desc::limb{ .m_Name = U == use::TAIL ? "Tail" : "Ear", .m_Start = Nm[std::size_t(b)], .m_End = Nm[std::size_t(Tip(b))], .m_Use = U }; };
                const auto Written = [&](const xskeleton_desc::limb& O) { return pD->m_LimbSetup == xskeleton_desc::limb_setup::CUSTOM && std::ranges::any_of(pD->m_Limbs, [&](const auto& E) { return E.m_Use == O.m_Use && E.m_Start == O.m_Start && E.m_End == O.m_End; }); };
                for (const auto& [U, pLabel, pHint] : { std::tuple{ use::TAIL, "Tail from here", "This bone and the line of bones under it are the tail: it follows as a wave, swings, and shows a mood" }
                                                      , std::tuple{ use::EAR,  "Ear from here",  "This bone and the line of bones under it are an ear, and the ones of the other side the other: they show a mood" } })
                {
                    const bool bIs = std::ranges::any_of(L, [&](const auto& O) { return O.m_Use == U && O.m_Start == N; }), bLine = Tip(iBone) != iBone;
                    if (ImGui::MenuItem(pLabel, nullptr, bIs, bLine))
                    {
                        std::vector<xskeleton_desc::limb> V;
                        for (auto O : L)
                        {
                            if (O.m_Use == U && bIs) { if (O.m_Start == N) O.m_Use = use::NONE; }           // (said to be none: it stays in the list as that, or it would be guessed again)
                            else if (O.m_Use == U && (U == use::TAIL || !Written(O))) continue;
                            else if (const int s = Idx(O.m_Start); (O.m_Use == U || O.m_Use == use::NONE) && s >= 0 && (Under(s, iBone) || Under(iBone, s))) continue;
                            else if (const int s = Idx(O.m_Start), e = Idx(O.m_End); !bIs && (O.m_Use == use::TAIL || O.m_Use == use::EAR) && s >= 0 && e >= 0)
                            {   // (the other kind: a bone is one part, so a tail that reaches into the new ear ends before it, and one that begins on its line goes)
                                const int p = Pa[std::size_t(iBone)]; const bool bCut = Under(s, iBone) && Under(iBone, e);
                                if ((bCut && (p < 0 || p == s || s == iBone)) || (Under(iBone, s) && Under(s, Tip(iBone)))) continue;
                                if (bCut) O.m_End = Nm[std::size_t(p)];
                            }
                            V.push_back(std::move(O));
                        }
                        if (!bIs)
                        {
                            V.push_back(Row(iBone, U));
                            if (U == use::EAR)
                            {
                                std::vector<std::string_view> Vw(Nm.begin(), Nm.end()); const int m = xanimation::FindMirrorBone(Vw, iBone);
                                if (m >= 0 && m != iBone && Tip(m) != m && std::ranges::none_of(V, [&](const auto& O) { return O.m_Use == U && O.m_Start == Nm[std::size_t(m)]; })) V.push_back(Row(m, U));
                                xskeleton_joints::NameEars(V, xanimation::skeleton_view{ Pa }, Vw, Rp, Body);
                            }
                        }
                        Set(Body, V);
                    }
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("%s", bLine ? pHint : "It needs a line of two bones or more, and this one has none under it");
                }
            }
            if (ImGui::BeginMenu("Start of"))
            {
                for (std::size_t i = 0; i < L.size(); ++i) if (ImGui::MenuItem(L[i].m_Name.c_str(), nullptr, L[i].m_Start == N)) { auto V = L; V[i].m_Start = N; Set(Body, V); }
                if (ImGui::MenuItem("New limb")) { auto V = L; V.push_back({ .m_Name = NewName(), .m_Start = N }); Set(Body, V); }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("End of"))
            {
                for (std::size_t i = 0; i < L.size(); ++i) if (ImGui::MenuItem(L[i].m_Name.c_str(), nullptr, L[i].m_End == N)) { auto V = L; V[i].m_End = N; Set(Body, V); }
                if (ImGui::MenuItem("New limb")) { auto V = L; V.push_back({ .m_Name = NewName(), .m_End = N }); Set(Body, V); }
                ImGui::EndMenu();
            }
            {   // New limb from the selected bones (UE's "new chain from the selected bones"): the top one is the start, the deepest the end
                int Top = -1, Deep = -1;
                for (const int b : m_Selected) if (b >= 0 && b < int(Nm.size()) && std::all_of(m_Selected.begin(), m_Selected.end(), [&](int o) { return Under(b, o); })) Top = b;
                for (const int b : m_Selected) if (b >= 0 && b < int(Nm.size()) && std::all_of(m_Selected.begin(), m_Selected.end(), [&](int o) { return Under(o, b); })) Deep = b;
                const bool bOK = m_Selected.size() >= 2 && Top >= 0 && Deep >= 0 && Top != Deep;
                if (ImGui::MenuItem("New limb from the selected bones", nullptr, false, bOK)) { auto V = L; V.push_back({ .m_Name = NewName(), .m_Start = Nm[std::size_t(Top)], .m_End = Nm[std::size_t(Deep)] }); Set(Body, V); }
                if (!bOK && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("Select two or more bones of one chain (Ctrl+click in the tree or the view): the top one becomes the start, the deepest the end");
            }
            for (std::size_t i = 0; i < L.size(); ++i)
            {   // Mirror limb (UE's Mirror Chain): the limb this bone is in, on the other side
                const int s = [&] { for (std::size_t k = 0; k < Nm.size(); ++k) if (Nm[k] == L[i].m_Start) return int(k); return -1; }();
                const int e = [&] { for (std::size_t k = 0; k < Nm.size(); ++k) if (Nm[k] == L[i].m_End) return int(k); return -1; }();
                if (s < 0 || e < 0 || !Under(s, iBone) || !Under(iBone, e)) continue;
                std::vector<std::string_view> Vw(Nm.begin(), Nm.end());
                const int ms = xanimation::FindMirrorBone(Vw, s), me = xanimation::FindMirrorBone(Vw, e);
                const bool bThere = ms >= 0 && me >= 0 && std::any_of(L.begin(), L.end(), [&](const auto& O) { return O.m_Start == Nm[std::size_t(ms)] && O.m_End == Nm[std::size_t(me)]; });
                const bool bOK = ms >= 0 && me >= 0 && ms != s && !bThere;
                std::string Name = L[i].m_Name;
                if (const auto p = Name.find("Left"); p != std::string::npos) Name.replace(p, 4, "Right"); else if (const auto q = Name.find("Right"); q != std::string::npos) Name.replace(q, 5, "Left"); else Name += " (mirror)";
                if (ImGui::MenuItem(std::format("Mirror {} to the other side", L[i].m_Name).c_str(), nullptr, false, bOK)) { auto V = L; V.push_back({ .m_Name = Name, .m_Start = Nm[std::size_t(ms)], .m_End = Nm[std::size_t(me)], .m_Use = L[i].m_Use }); Set(Body, V); }
                if (!bOK && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("%s", bThere ? "the other side already has it" : "no bone on the other side matches by name");
            }
            const auto G = GuessLimbs();
            for (std::size_t i = 0; i < L.size(); ++i)
            {   // the limb's use and its reset to the guess (were the IK tab's per-limb fields; item 5: limbs are edited on the bones)
                int s0 = -1, e0 = -1; for (std::size_t k = 0; k < Nm.size(); ++k) { if (Nm[k] == L[i].m_Start) s0 = int(k); if (Nm[k] == L[i].m_End) e0 = int(k); }
                if (s0 < 0 || e0 < 0 || !Under(s0, iBone) || !Under(iBone, e0)) continue;
                if (ImGui::BeginMenu(std::format("{}: use", L[i].m_Name).c_str()))
                {
                    for (const auto& [U, pName, pHint] : { std::tuple{ xskeleton_desc::limb_use::PLANT, "Plant", "the end stays on the ground (foot IK in Play, Feet planted here)" }
                                                         , std::tuple{ xskeleton_desc::limb_use::REACH, "Reach", "the end goes to targets (a hand)" }
                                                         , std::tuple{ xskeleton_desc::limb_use::TAIL, "Tail", "it follows as a wave, swings, and shows a mood" }
                                                         , std::tuple{ xskeleton_desc::limb_use::EAR, "Ear", "it shows a mood" }
                                                         , std::tuple{ xskeleton_desc::limb_use::NONE, "None", "no IK on this limb, and it is not taken for a tail or an ear" } })
                    {
                        if (ImGui::MenuItem(pName, nullptr, L[i].m_Use == U) && L[i].m_Use != U) { auto V = L; V[i].m_Use = U; Set(Body, V); }
                        if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", pHint);
                    }
                    ImGui::EndMenu();
                }
                const xskeleton_desc::limb* pG = nullptr;
                for (const auto& O : G.m_Limbs) if (O.m_Name == L[i].m_Name) pG = &O;
                const bool bDiff = pG && (pG->m_Start != L[i].m_Start || pG->m_End != L[i].m_End || pG->m_Use != L[i].m_Use);
                if (ImGui::MenuItem(std::format("Reset {} to the guess", L[i].m_Name).c_str(), nullptr, false, bDiff)) { auto V = L; V[i] = *pG; Set(Body, V); }
                if (!bDiff && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("%s", pG ? "it is already what Try your best gives" : "Try your best has no limb by this name");
            }
            for (std::size_t i = 0; i < L.size(); ++i)
            {   // Select its bones (Tomas: "Select its bones should be in the pull down menu of the IK in the hierarchy")
                int s0 = -1, e0 = -1; for (std::size_t k = 0; k < Nm.size(); ++k) { if (Nm[k] == L[i].m_Start) s0 = int(k); if (Nm[k] == L[i].m_End) e0 = int(k); }
                if (s0 < 0 || e0 < 0 || !Under(s0, iBone) || !Under(iBone, e0)) continue;
                if (ImGui::MenuItem(std::format("Select the bones of {}", L[i].m_Name).c_str())) { std::set<int> B; for (int b = e0; b >= 0; b = Pa[std::size_t(b)]) { B.insert(b); if (b == s0) break; } m_Selected = std::move(B); }
            }
            ImGui::Separator();
            const bool bIn = Body == N || std::any_of(L.begin(), L.end(), [&](const auto& O) { return O.m_Start == N || O.m_End == N; });
            if (ImGui::MenuItem("Not in IK", nullptr, false, bIn))
            {
                std::vector<xskeleton_desc::limb> V;
                for (auto O : L) if (O.m_Start != N && O.m_End != N) V.push_back(O); else if (O.m_Use == xskeleton_desc::limb_use::TAIL || O.m_Use == xskeleton_desc::limb_use::EAR) { O.m_Use = xskeleton_desc::limb_use::NONE; V.push_back(O); }      // (else it would be guessed again)
                Set(Body == N ? std::string() : Body, V);
            }
            if (!bIn && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("This bone starts or ends no limb and is not the body bone");
            const bool bEx = IKExcluded(iBone);
            if (ImGui::MenuItem("Exclude from IK", nullptr, bEx)) Pending = SetIKExcludeCmd(iBone, !bEx);
            if (ImGui::IsItemHovered()) xeditor::hint::Text("The full-body IK leaves an excluded bone still (the head, the fingers); every other bone may turn");
        }
        // The bones the test pose turned from the pull's start (what IK moved): "Moved: Hips 12.3, LThigh 8.1, ..." (> 0.1 degree)
        std::string MovedBones() const noexcept
        {
            const auto& A = m_PullBase.m_Rotation; const auto& B = m_TestPose.m_Rotation;
            if (A.size() != B.size() || A.empty()) return "Moved: no pull yet";
            std::vector<std::pair<float, int>> M;
            for (std::size_t i = 0; i < A.size() && i < m_JNames.size(); ++i)
            {
                const float d = 2.0f * std::acos(std::min(1.0f, std::abs(xmath::fquat::Dot(A[i], B[i])))) * 57.29578f;
                if (d > 0.1f) M.push_back({ d, int(i) });
            }
            std::ranges::sort(M, std::greater<>{});
            std::string S = "Moved:"; for (const auto& [d, i] : M) S += std::format(" {} {:.1f},", m_JNames[std::size_t(i)], d);
            return M.empty() ? "Moved: none" : S.substr(0, S.size() - 1);
        }
        bool IKExcluded(int iBone) noexcept
        {
            const auto* pD = Desc();
            return pD && iBone >= 0 && iBone < int(m_JNames.size()) && std::ranges::find(pD->m_IKExclude, m_JNames[std::size_t(iBone)]) != pD->m_IKExclude.end();
        }
        std::string SetIKExcludeCmd(int iBone, bool bExclude) const noexcept { return std::format("SetIKExclude -Bone {} -Exclude {}", xeditor::Quote(m_JNames[std::size_t(iBone)]), bExclude ? 1 : 0); }

        // The IK tab: one row per limb (R194: picked bones, the whole chain, guess vs yours, what uses it, reset to the guess), Try your best
        // greyed when it would change nothing, and the Constraints tab's test pose to see the limbs work
        void RenderIKPanel() noexcept
        {
            auto* pD = Desc();
            if (!pD) return;
            std::vector<std::string> Nm; std::vector<std::int32_t> Pa; xanimation::pose Rp;
            const bool bRig = JointRig(Nm, Pa, Rp);
            m_IKBones = Nm;
            std::vector<std::string_view> Vw(Nm.begin(), Nm.end());
            const auto Guess = GuessLimbs();
            const bool bAuto = pD->m_LimbSetup != xskeleton_desc::limb_setup::CUSTOM;
            // what is in use: Custom, the rows; Auto, the guess the compiler makes (shown so it can be edited: an edit writes it down)
            xskeleton_joints::body_rig B;
            std::vector<xskeleton_desc::limb> Shown = pD->m_Limbs; std::string Body = pD->m_BodyBone;
            if (bRig)
            {
                Shown = xskeleton_joints::UsedLimbs(*pD, xanimation::skeleton_view{ Pa }, Vw, Rp, B, Body);
            }
            m_IK.m_Setup = pD->m_LimbSetup; m_IK.m_Body = Body;
            m_IK.m_Origin = bAuto ? std::string("guessed at every compile (Auto)") : pD->m_LimbsFrom.empty() ? std::string("your list") : pD->m_LimbsFrom;
            m_IK.m_Origin += std::format(" - {} limbs, edited on the Bone Hierarchy (its IK column and right-click IK menu)", Shown.size());     // (item 5, Tomas 2026-12-01: no per-limb field block)
            m_IK.m_Problems.clear(); for (const auto& W : B.m_Why) m_IK.m_Problems += (m_IK.m_Problems.empty() ? "" : "; ") + W;
            if (!bRig) m_IK.m_Problems = "(compile the skeleton first)"; else if (m_IK.m_Problems.empty()) m_IK.m_Problems = "none";
            // Try your best: only when it would change something (R194: an action that cannot work is disabled, with the reason)
            const bool bSameAsGuess = Guess.m_bOK && !bAuto && Body == Guess.m_Body && LimbsText(Shown) == LimbsText(Guess.m_Limbs);
            m_IK.m_bTryOK = Guess.m_bOK && !bSameAsGuess;
            m_IK.m_TryLabel = !Guess.m_bOK ? "Try your best (compile the skeleton first)" : bSameAsGuess ? "Try your best (nothing to change: the rows are its result)" : "Try your best";

            SyncSaved(m_IK.m_Saved);
            m_IKInspector.Show();
            ApplySaved(m_IK.m_Saved);


            if (std::exchange(m_IK.m_bTry, false)) { (void)TryYourBestLimbs(); return; }
            if (m_IK.m_Setup != pD->m_LimbSetup)
                (void)SetLimbs(m_IK.m_Setup, Body, m_IK.m_Setup == xskeleton_desc::limb_setup::CUSTOM ? Shown : pD->m_Limbs, bAuto ? std::string("written down from the Auto guess") : pD->m_LimbsFrom);
            else if (m_IK.m_Body != Body)
                (void)SetLimbs(xskeleton_desc::limb_setup::CUSTOM, m_IK.m_Body, Shown, bAuto ? std::string("modified from the Auto guess") : pD->m_LimbsFrom.empty() || pD->m_LimbsFrom.starts_with("modified from ") ? pD->m_LimbsFrom : "modified from " + pD->m_LimbsFrom);
        }

        void RenderConstraintsPanel() noexcept
        {
            SyncConstraints(); SyncSaved(m_CProps.m_Saved);
            m_ConstraintsInspector.Show();
            m_bCPCommitted = !ImGui::IsAnyItemActive();      // (an edit is applied when it ends - a drag is not an undo step per frame)
            ApplyConstraints(); ApplySaved(m_CProps.m_Saved);
            m_Scene.m_State.m_bHideLabel = !m_CProps.m_Test.m_bShowLabels;      // (the camera globe's distance words follow Show labels too)
        }

        void SyncConstraints() noexcept
        {
            using namespace xanimation;
            auto& C = m_CProps;
            auto* pDesc = Desc();
            C.m_bMode = m_bJointsMode; C.m_Message = m_JointMsg;
            if (!pDesc || !UpdateJoints()) { C.m_Sel = {}; C.m_Sel.m_Bone = "(compile the skeleton to see its constraints)"; return; }
            C.m_bLimitsOn = pDesc->m_JointLimits == xskeleton_desc::joint_limits_mode::ON;
            C.m_Whole.m_Profile = static_cast<cp_profile>(int(m_JointRes.m_Profile));
            int nReviewed = 0; for (const auto& O : pDesc->m_JointOverrides) nReviewed += O.m_Review == xskeleton_desc::joint_review::REVIEWED;
            C.m_Whole.m_Counts  = std::format("preset {}, overrides {}, reviewed {}", m_JointRes.m_nPreset, m_JointRes.m_nOverride, nReviewed);
            C.m_Whole.m_Counts2 = std::format("generic (review) {}, driven helpers {}, no limit {}", m_JointRes.m_nGeneric, m_JointRes.m_nDriven, m_JointRes.m_nUnspecified);
            C.m_Whole.m_Show = static_cast<cp_show>(int(m_JFilter));
            {
                const auto Att = JointAttention();
                C.m_Attention.resize(Att.size());
                for (std::size_t i = 0; i < Att.size(); ++i) { auto& R = C.m_Attention[i]; R.m_Label = m_JNames[Att[i].m_Bone]; R.m_Detail = Att[i].m_Why; R.m_Bone = Att[i].m_Bone; R.m_bHasB = Att[i].m_bFrame; }
            }
            // the selected bone
            const int b = SelectedJoint();
            auto& S = C.m_Sel;
            S.m_bHas = b >= 0 && b < int(m_JNames.size());
            if (!S.m_bHas) { S.m_Bone = "(click a bone in the view)"; S.m_OtherSide.clear(); S.m_Source.clear(); S.m_Review.clear(); S.m_bIncluding = false; return; }
            const auto& L = m_JointRes.m_Limits[b];
            std::vector<std::string_view> Views(m_JNames.begin(), m_JNames.end());
            const int Other = FindMirrorBone(Views, b);
            S.m_Bone = m_JNames[b]; S.m_OtherSide = Other >= 0 && Other != b ? m_JNames[Other] : std::string(); S.m_bSymmetry = m_bJointSymmetry;
            S.m_Source = m_JointRes.m_Source[b];
            const auto* pO = pDesc->findJointOverride(m_JNames[b]);
            S.m_Review = !pO ? "not reviewed (from the profile)" : pO->m_Review == xskeleton_desc::joint_review::REVIEWED ? "reviewed" : pO->m_Review == xskeleton_desc::joint_review::NEEDS_REVIEW ? "needs review (changed since)" : "pending";
            if (!ImGui::IsAnyItemActive())      // (never under a drag: the field the user moves keeps its value until the edit ends)
            {
                constexpr float D = 57.29578f;
                S.m_Shape = static_cast<cp_shape>(int(L.m_Type));
                S.m_Bend = { L.m_HingeMin * D, L.m_HingeMax * D }; S.m_ConeCentre = { L.m_SwingCy * D, L.m_SwingCz * D }; S.m_ConeRadius = { L.m_SwingRy * D, L.m_SwingRz * D }; S.m_Twist = { L.m_TwistCentre * D, L.m_TwistHalf * D };
                S.m_AxisY = static_cast<cp_axis>(int(L.m_SwingY)); S.m_AxisZ = static_cast<cp_axis>(int(L.m_SwingZ)); S.m_AxisTwist = static_cast<cp_axis>(int(L.m_Twist));
                S.m_Frame.m_Roll = m_JFrameRoll;
            }
            S.m_bIncluding = m_bJInclude && m_JIncludeBone == b;
            S.m_Include = !S.m_bIncluding ? std::string() : m_bJIncludeValid ? xskeleton_joints::Describe(m_JIncludeProposal) + (m_JIncludeRep.m_nOffModel ? "  (this pose bends sideways: a hinge cannot hold it - Make it a ball)" : "") : std::string("pull the orange handle into the pose");
            const bool bNeedsFrame = m_JointRes.m_Source[b].find("frame needs confirmation") != std::string::npos;
            S.m_Frame.m_State = bNeedsFrame ? "needs confirmation" : (pO && pO->m_bFrameSet) ? "confirmed" : "suggested";
            S.m_Frame.m_bPending = m_bJFramePending && m_JFrameBone == b;
        }

        void ApplyConstraints() noexcept
        {
            using namespace xanimation;
            auto& C = m_CProps;
            auto* pDesc = Desc();
            if (C.m_bMode != m_bJointsMode) { m_bJointsMode = C.m_bMode; if (m_bJointsMode) EnterJoints(); else LeaveJoints(); }
            if (!pDesc || !UpdateJoints()) return;
            if (C.m_bLimitsOn != (pDesc->m_JointLimits == xskeleton_desc::joint_limits_mode::ON)) m_JointMsg = JointCommand(std::format("JointLimits -Mode {}", C.m_bLimitsOn ? "On" : "Off"));
            if (C.m_bLimitsOn && int(C.m_Whole.m_Profile) != int(pDesc->m_JointProfile))
            { static constexpr const char* Pn[] = { "None", "Humanoid v1", "Humanoid v2", "Humanoid v3", "Humanoid v4", "Creature v1" }; m_JointMsg = JointCommand(std::format("JointLimits -Profile \"{}\"", Pn[int(C.m_Whole.m_Profile) % 6])); }
            m_JFilter = static_cast<joint_filter>(int(C.m_Whole.m_Show));
            if (std::exchange(C.m_FromAnims.m_bFind, false))
            {
                m_bFitUseList = false; FitLoadSources();
                C.m_FromAnims.m_Animations.clear();
                for (const auto& S : m_FitSources) if (!S.m_bStale) { xrsc::anim_package P; P.m_Instance.m_Value = std::stoull(S.m_Package, nullptr, 16); C.m_FromAnims.m_Animations.push_back(P); }
                m_JointMsg = std::format("{} animation package(s) found for this skeleton", C.m_FromAnims.m_Animations.size());
            }
            if (std::exchange(C.m_FromAnims.m_bRun, false))
            {
                m_bFitUseList = true; FitLoadSources(); m_FitRows.clear();
                m_JointMsg = C.m_FromAnims.m_Animations.empty() ? std::string("no animation packages in the list: press Find animation packages") : FitAnalyze();
                if (!m_FitRows.empty()) m_JointMsg += "\n" + FitApply();
            }
            for (auto& R : C.m_Attention)
            {
                if (std::exchange(R.m_bA, false)) m_Selected = { R.m_Bone };
                if (std::exchange(R.m_bB, false)) { const auto& Fq = m_JointRes.m_Limits[R.m_Bone].m_Frame; m_JointMsg = JointCommand(std::format("JointSet -Bone {} -Frame \"{} {} {} {}\"", xeditor::Quote(m_JNames[R.m_Bone]), Fq.m_X, Fq.m_Y, Fq.m_Z, Fq.m_W)); }
            }
            // the selected bone
            auto& S = C.m_Sel;
            const int b = SelectedJoint();
            if (!S.m_bHas || b < 0 || b >= int(m_JNames.size())) return;
            const auto& L = m_JointRes.m_Limits[b];
            const auto& Name = m_JNames[b];
            m_bJointSymmetry = S.m_bSymmetry;
            const bool bSym = m_bJointSymmetry && !S.m_OtherSide.empty();
            const std::string Mir = bSym ? " -Mirror 1" : "";
            constexpr float D = 57.29578f;
            auto Diff = [](float a, float b) { return std::abs(a - b) > 1e-3f; };
            if (m_bCPCommitted)
            {
                static constexpr const char* Geos[] = { "Free", "Fixed", "Hinge", "Ball" };
                static constexpr const char* Ax[]   = { "Free", "Limited", "Locked" };
                if (int(S.m_Shape) != int(L.m_Type)) m_JointMsg = JointCommand(std::format("JointSet -Bone {} -Geometry {}{}", xeditor::Quote(Name), Geos[int(S.m_Shape) & 3], Mir));
                else if (L.m_Type == joint_type::HINGE && (Diff(S.m_Bend.m_X, L.m_HingeMin * D) || Diff(S.m_Bend.m_Y, L.m_HingeMax * D)))
                    m_JointMsg = JointCommand(std::format("JointSet -Bone {} -Hinge \"{} {}\"{}", xeditor::Quote(Name), S.m_Bend.m_X, S.m_Bend.m_Y, Mir));
                else if (L.m_Type == joint_type::BALL)
                {
                    if (Diff(S.m_ConeCentre.m_X, L.m_SwingCy * D) || Diff(S.m_ConeCentre.m_Y, L.m_SwingCz * D) || Diff(S.m_ConeRadius.m_X, L.m_SwingRy * D) || Diff(S.m_ConeRadius.m_Y, L.m_SwingRz * D))
                        m_JointMsg = JointCommand(std::format("JointSet -Bone {} -Swing \"{} {} {} {}\"{}", xeditor::Quote(Name), S.m_ConeCentre.m_X, S.m_ConeCentre.m_Y, S.m_ConeRadius.m_X, S.m_ConeRadius.m_Y, Mir));
                    else if (Diff(S.m_Twist.m_X, L.m_TwistCentre * D) || Diff(S.m_Twist.m_Y, L.m_TwistHalf * D))
                        m_JointMsg = JointCommand(std::format("JointSet -Bone {} -Twist \"{} {}\"{}", xeditor::Quote(Name), S.m_Twist.m_X, S.m_Twist.m_Y, Mir));
                    else if (int(S.m_AxisY) != int(L.m_SwingY) || int(S.m_AxisZ) != int(L.m_SwingZ) || int(S.m_AxisTwist) != int(L.m_Twist))
                        m_JointMsg = JointCommand(std::format("JointSet -Bone {} -Axes \"{} {} {}\"{}", xeditor::Quote(Name), Ax[int(S.m_AxisY) % 3], Ax[int(S.m_AxisZ) % 3], Ax[int(S.m_AxisTwist) % 3], Mir));
                }
                if (Diff(S.m_Frame.m_Roll, m_JFrameRoll))
                { m_JFrameRoll = S.m_Frame.m_Roll; m_bJFramePending = true; m_JFrameBone = b; m_JFrameNew = (L.m_Frame * details::AxisAngle(details::AxX, m_JFrameRoll / D)).NormalizeCopy(); }
            }
            if (std::exchange(S.m_bIncludeStart, false)) { m_bJInclude = true; m_bJIncludeBall = false; m_JIncludeBone = b; m_bTestPose = false; m_PullNote.clear(); }
            if (std::exchange(S.m_bIncludeAccept, false) && m_bJIncludeValid) m_JointMsg = IncludeAccept(bSym);
            if (std::exchange(S.m_bIncludeBall, false)) m_bJIncludeBall = true;
            if (std::exchange(S.m_bIncludeCancel, false)) { m_bJInclude = m_bJIncludeBall = false; m_bTestPose = false; m_PullNote.clear(); m_JointKey.clear(); }
            if (std::exchange(S.m_bCheck, false) && m_JCheckT < 0) { m_JCheckT = 0; m_JCheckBone = b; }
            if (std::exchange(S.m_bReviewed, false)) { m_JointMsg = JointCommand(std::format("JointReview -Bone {}{} -By User", xeditor::Quote(Name), Mir)); m_JCheckT = -1; m_JCheckLabel.clear(); }
            if (std::exchange(S.m_bReset, false)) m_JointMsg = JointCommand(std::format("JointReset -Bone {}{}", xeditor::Quote(Name), Mir));
            if (std::exchange(S.m_bMirror, false) && !S.m_OtherSide.empty()) MirrorJoint(Name);
            auto& F = S.m_Frame;
            if (std::exchange(F.m_bConfirm, false)) { const auto& Fq = L.m_Frame; m_JointMsg = JointCommand(std::format("JointSet -Bone {} -Frame \"{} {} {} {}\"{}", xeditor::Quote(Name), Fq.m_X, Fq.m_Y, Fq.m_Z, Fq.m_W, Mir)); }
            if (std::exchange(F.m_bSnapPose, false)) { xmath::fquat Fq; if (FrameFromPoseBend(b, Fq)) { m_bJFramePending = true; m_JFrameBone = b; m_JFrameNew = Fq; } else m_JointMsg = "Snap to the pose's bend: pull the chain so this joint is clearly bent first (more than 3 degrees)"; }
            if (std::exchange(F.m_bSnapClips, false)) { xmath::fquat Fq; if (FrameFromClips(b, Fq)) { m_bJFramePending = true; m_JFrameBone = b; m_JFrameNew = Fq; } else m_JointMsg = "Snap to clips: no package on this skeleton moves this joint enough to say its bend axis"; }
            if (std::exchange(F.m_bTurnRange, false) && m_bJFramePending) ApplyFrame(false, bSym);
            if (std::exchange(F.m_bKeepRange, false) && m_bJFramePending) ApplyFrame(true, bSym);
            if (std::exchange(F.m_bCancel, false)) { m_bJFramePending = false; m_JFrameRoll = 0; }
        }

        // Names over the bones: the hovered and the selected ones, or all of them
        void RenderLabels(const xskeleton::skeleton& Skeleton, const ImVec2& Min, const ImVec2& Size, const ImVec2& Mouse) noexcept
        {
            auto* pDraw = ImGui::GetWindowDrawList();
            auto Project = [&](const xmath::fvec3& P, ImVec2& Out)
            {
                const xmath::fvec4 Clip = m_Scene.m_View.getW2C() * xmath::fvec4(P, 1.0f);
                if (Clip.m_W <= 1.0e-4f) return false;
                // NOT "1.0f - NDC.y": getV2CScales() (feeding into getW2C()'s own projection) already
                // flips Y for this engine's Vulkan convention so NDC comes out Y-up - flipping again here
                // double-inverts it, the same bug the original example's own getC2S() carries an explicit
                // comment warning against. Confirmed live against the original: this put high-world-Y
                // bones' labels at the bottom of the screen instead of the top.
                Out = ImVec2(Min.x + (Clip.m_X / Clip.m_W * 0.5f + 0.5f) * Size.x, Min.y + (Clip.m_Y / Clip.m_W * 0.5f + 0.5f) * Size.y);
                return true;
            };
            const auto Bones = Skeleton.getBones();
            const int nBones = std::min<int>(int(Bones.size()), 200);
            for (int i = 0; i < nBones; ++i)
            {
                const bool bShow = m_Settings.m_bAlwaysShowNames || m_Selected.count(i) || i == m_iHovered;
                if (!bShow) continue;
                // The bone's own wedge is drawn as the segment from ITS PARENT's joint to its own joint
                // (see BuildWedgeGeometry's A/B, xskeleton_editor_view.h:600-601) - labeling at either
                // endpoint (this bone's own position, or its parent's) reads as ambiguous about which
                // segment the name belongs to when several bones meet at a joint. The midpoint of that
                // same segment is unambiguous. A parentless (root) bone has no segment of its own (it
                // only gets a marker, not a wedge - see the "only parentless bones get a marker" comment
                // nearby) so it falls back to its own joint position.
                const int  iParent = Bones[i].m_iParent;
                const auto Anchor  = iParent < 0 ? m_Scaled[i].m_Position : (m_Scaled[iParent].m_Position + m_Scaled[i].m_Position) * 0.5f;
                ImVec2 Screen;
                if (!Project(Anchor, Screen)) continue;
                const auto Name = EffectiveName(Skeleton, i);
                const bool bStrong = m_Selected.count(i) || i == m_iHovered;
                pDraw->AddText(ImVec2(Screen.x + 6, Screen.y - 6), bStrong ? IM_COL32(255, 255, 255, 255) : IM_COL32(220, 220, 220, 150), Name.c_str());
            }
            (void)Mouse;
        }
    };

    inline const xeditor::auto_register_resource_editor g_Registration
    { xskeleton_desc::resource_type_guid_v
    , [](xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) -> std::unique_ptr<xeditor::resource_editor>
      { return std::make_unique<session>(Guid, LibraryGuid, pDevice); }
    };

    inline const xeditor::auto_register_thumbnail_renderer g_ThumbReg{ xrsc::skeleton_type_guid_v, []{ return std::make_unique<thumbnail_renderer>(); } };
}

#endif // XSKELETON_EDITOR_H
