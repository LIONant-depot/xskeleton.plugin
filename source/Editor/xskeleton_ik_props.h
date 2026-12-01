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
// closed (people edit on the Bone Hierarchy: its IK column and right-click IK menu). Item 5 (Tomas 2026-12-01, "a bad design"): the per-limb
// field block is gone; a limb's start, end, use and reset to the guess are all in the Bone Hierarchy's IK menu.

namespace xskeleton_editor
{
    struct ik_props
    {
        xskeleton_desc::limb_setup              m_Setup = xskeleton_desc::limb_setup::AUTO;
        std::string                             m_Body;
        cp_poses                                m_Saved;      // the saved tests (goals; the skeleton's data, so on the right - Tomas 2026-11-30), the same list as Joint Limits
        std::string                             m_Origin, m_Problems, m_TryLabel = "Try your best";
        bool                                    m_bTry = false, m_bTryOK = true;
        XPROPERTY_DEF
        ( "IK", ik_props
        , obj_member<"Origin",   &ik_props::m_Origin, member_flags<flags::SHOW_READONLY>, member_help<"Where these limbs came from: a preset, the guess, modified from one, or your own list. The rows are what is used, whatever their origin">>
        , obj_member<"Setup",    &ik_props::m_Setup, member_enum_span<xskeleton_desc::limb_setup_v>, member_help<"Auto: the limbs are guessed every compile (bone names, else shape); editing a row writes them down. Custom: the limbs on the Bone Hierarchy are used as they are - nothing guessed; no rows means no IK (a door)">>
        , obj_member<"BodyBone", &ik_props::m_Body, member_help<"The bone that moves when the feet stay planted (usually the hips): pick it from the skeleton's bones">>
        , obj_member<"TryYourBest", +[](ik_props& O, bool bRead, std::string& V) { if (bRead) V = O.m_TryLabel; else if (O.m_bTryOK) O.m_bTry = true; }, member_ui<std::string>::button<>
                    , member_help<"Writes the guess (a humanoid by its names: xLION IK for Humans; any other body: its legs) into the rows; then fix what it got wrong. Greyed when it would change nothing">
                    , member_dynamic_flags<+[](const ik_props& O) { xproperty::flags::type F{}; F.m_bShowReadOnly = !O.m_bTryOK; return F; }> >
        , obj_member<"Problems", &ik_props::m_Problems, member_flags<flags::SHOW_READONLY>, member_help<"Limbs that cannot be used, and why">>
        , obj_member<"SavedTests", &ik_props::m_Saved >
        )
    };
    XPROPERTY_REG(ik_props)
}
#endif
