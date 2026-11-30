#ifndef XSKELETON_IK_PROPS_H
#define XSKELETON_IK_PROPS_H
#pragma once
// The IK tab of the skeleton editor (R191, Tomas 2026-11-30: "the IK should be another tab in the Skeleton Editor... the IK tab could have a
// try your best type of button... then the user would have to fix whatever the try your best fail to do properly"). Any body (R188): the
// limbs are a list, empty = no IK (a door). Plain data like the Constraints panel: the session fills it from the descriptor each frame,
// the shared inspector draws it, and an edit or a button becomes the SetLimbs command (one undo step, the same as the console).
// R194 (Tomas's review 2026-11-30): the bones are picked, not typed (xeditor_bone_field.h); each limb is a row showing its whole chain,
// whether it is the guess/preset or set by you, what uses it, and a reset to the guess; Try your best is greyed with the reason when it
// would change nothing. R197: the test pose belongs to the Edit Mode (Constraints / IK) and lives on the left (Skeleton View); the Limbs list starts
// closed (people edit on the Bone Hierarchy: its IK column and right-click IK menu).

namespace xskeleton_editor
{
    struct ik_row
    {
        std::string                 m_Name, m_Start, m_End, m_Chain, m_Source, m_Status;
        xskeleton_desc::limb_use    m_Use = xskeleton_desc::limb_use::PLANT;
        bool                        m_bYours = false, m_bReset = false, m_bSelect = false;
        std::vector<int>            m_Bones;        // the chain's bones (not shown): Select its bones
        XPROPERTY_DEF
        ( "Limb", ik_row
        , obj_member<"Name",   &ik_row::m_Name,  member_help<"A label for you (Left leg, Front left paw, Tail)">>
        , obj_member<"Start",  &ik_row::m_Start, member_help<"The first bone of the chain (a thigh): pick it from the skeleton's bones">>
        , obj_member<"End",    &ik_row::m_End,   member_help<"The last bone of the chain (a foot); it must be under Start">>
        , obj_member<"Use",    &ik_row::m_Use,   member_enum_span<xskeleton_desc::limb_use_v>, member_help<"Plant: the end stays on the ground (foot IK). Reach: the end goes to targets (a hand). None: no IK on it">>
        , obj_member<"Chain",  &ik_row::m_Chain,  member_flags<flags::SHOW_READONLY>, member_help<"Every bone of the limb, Start to End, as in the Bone Hierarchy">>
        , obj_member<"Source", &ik_row::m_Source, member_flags<flags::SHOW_READONLY>, member_help<"The guess / the preset (what Try your best gives), or set by you">>
        , obj_member<"UsedBy", &ik_row::m_Status, member_flags<flags::SHOW_READONLY>, member_help<"What uses this limb today, or why nothing can">>
        , obj_member<"SelectItsBones", +[](ik_row& O, bool bRead, std::string& V) { if (bRead) V = "Select its bones"; else O.m_bSelect = true; }, member_ui<std::string>::button<>
                    , member_help<"Selects the limb's bones: the Bone Hierarchy and the view show them">
                    , member_dynamic_flags<+[](const ik_row& O) { xproperty::flags::type F{}; F.m_bShowReadOnly = O.m_Bones.empty(); return F; }> >
        , obj_member<"ResetToGuess", +[](ik_row& O, bool bRead, std::string& V) { if (bRead) V = "Reset to the guess"; else O.m_bReset = true; }, member_ui<std::string>::button<>
                    , member_help<"This row goes back to what Try your best gives for it (one undo step)">
                    , member_dynamic_flags<+[](const ik_row& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.m_bYours; return F; }> >
        )
    };

    struct ik_props
    {
        xskeleton_desc::limb_setup              m_Setup = xskeleton_desc::limb_setup::AUTO;
        std::string                             m_Body;
        std::vector<ik_row>                     m_Limbs;
        cp_poses                                m_Saved;      // the saved tests (goals; the skeleton's data, so on the right - Tomas 2026-11-30), the same list as Joint Limits
        std::string                             m_Origin, m_Problems, m_TryLabel = "Try your best";
        bool                                    m_bTry = false, m_bTryOK = true;
        XPROPERTY_DEF
        ( "IK", ik_props
        , obj_member<"Origin",   &ik_props::m_Origin, member_flags<flags::SHOW_READONLY>, member_help<"Where these limbs came from: a preset, the guess, modified from one, or your own list. The rows are what is used, whatever their origin">>
        , obj_member<"Setup",    &ik_props::m_Setup, member_enum_span<xskeleton_desc::limb_setup_v>, member_help<"Auto: the limbs are guessed every compile (bone names, else shape); editing a row writes them down. Custom: the rows below are used as they are - nothing guessed; no rows means no IK (a door)">>
        , obj_member<"BodyBone", &ik_props::m_Body, member_help<"The bone that moves when the feet stay planted (usually the hips): pick it from the skeleton's bones">>
        , obj_member<"Limbs",    &ik_props::m_Limbs, member_help<"The IK limbs, each a chain from Start down to End. Plant: the end stays on the ground (foot IK). Reach: the end goes to targets. None: no IK">>
        , obj_member<"TryYourBest", +[](ik_props& O, bool bRead, std::string& V) { if (bRead) V = O.m_TryLabel; else if (O.m_bTryOK) O.m_bTry = true; }, member_ui<std::string>::button<>
                    , member_help<"Writes the guess (a humanoid by its names: xLION IK for Humans; any other body: its legs) into the rows; then fix what it got wrong. Greyed when it would change nothing">
                    , member_dynamic_flags<+[](const ik_props& O) { xproperty::flags::type F{}; F.m_bShowReadOnly = !O.m_bTryOK; return F; }> >
        , obj_member<"Problems", &ik_props::m_Problems, member_flags<flags::SHOW_READONLY>, member_help<"Limbs that cannot be used, and why">>
        , obj_member<"SavedTests", &ik_props::m_Saved >
        )
    };
    XPROPERTY_REG(ik_row)
    XPROPERTY_REG(ik_props)
}
#endif
