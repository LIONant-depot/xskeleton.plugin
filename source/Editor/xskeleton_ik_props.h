#ifndef XSKELETON_IK_PROPS_H
#define XSKELETON_IK_PROPS_H
#pragma once
// The IK tab of the skeleton editor (R191, Tomas 2026-11-30: "the IK should be another tab in the Skeleton Editor... the IK tab could have a
// try your best type of button... then the user would have to fix whatever the try your best fail to do properly"). Any body (R188): the
// limbs are a list, empty = no IK (a door). Plain data like the Constraints panel: the session fills it from the descriptor each frame,
// the shared inspector draws it, and an edit or a button becomes the SetLimbs command (one undo step, the same as the console).

namespace xskeleton_editor
{
    struct ik_props
    {
        xskeleton_desc::limb_setup              m_Setup = xskeleton_desc::limb_setup::AUTO;
        std::string                             m_Body;
        std::vector<xskeleton_desc::limb>       m_Limbs;
        std::string                             m_Legs, m_Problems;
        bool                                    m_bTry = false;
        XPROPERTY_DEF
        ( "IK", ik_props
        , obj_member<"Setup",    &ik_props::m_Setup, member_enum_span<xskeleton_desc::limb_setup_v>, member_help<"Auto: the limbs are guessed every compile (bone names, else shape). Custom: the Limbs list below is used as it is - nothing guessed; an empty list means no IK (a door)">>
        , obj_member<"BodyBone", &ik_props::m_Body, member_help<"Custom: the bone that moves when the feet stay planted (usually the hips)">>
        , obj_member<"Limbs",    &ik_props::m_Limbs, member_help<"Custom: the IK limbs, each a chain from Start down to End. Plant: the end stays on the ground (foot IK). Reach: the end goes to targets. None: no IK">>
        , obj_member<"TryYourBest", +[](ik_props& O, bool bRead, std::string& V) { if (bRead) V = "Try your best"; else O.m_bTry = true; }, member_ui<std::string>::button<>, member_help<"Guesses the limbs (bone names, else shape) into the list and switches to Custom: then fix what the guess got wrong">>
        , obj_member<"InUse",    &ik_props::m_Legs, member_flags<flags::SHOW_READONLY>, member_help<"The legs foot IK uses now (what the compiler will store)">>
        , obj_member<"Problems", &ik_props::m_Problems, member_flags<flags::SHOW_READONLY>, member_help<"Custom limbs that cannot be used, and why">>
        )
    };
    XPROPERTY_REG(ik_props)
}
#endif
