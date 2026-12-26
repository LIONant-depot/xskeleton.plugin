#ifndef XSKELETON_JOINTS_H
#define XSKELETON_JOINTS_H
#pragma once
// Joint limits of a skeleton (xLION_Docs animation_skeleton_joints_design_v2, J1), shared by the compiler and the editor so both resolve the
// same way: every bone from its override, else the pinned profile through the bone mapping, else Unspecified (free). Deterministic from
// the descriptor and the skeleton alone. The evaluator is xanimation::joint_limit (dependencies/xAnimation/source/ik/xanimation_joint_limits.h).
#include "plugins/xskeleton.plugin/source/xskeleton_descriptor.h"
#include "dependencies/xAnimation/source/xanimation.h"
#include "dependencies/xAnimation/source/motion/xanimation_springs.h"
#include "dependencies/xAnimation/source/motion/xanimation_mood_body.h"
#include "dependencies/xstrtool/source/xstrtool.h"
#include <format>
#include <charconv>

namespace xskeleton_joints
{
    struct resolution
    {
        std::vector<xanimation::joint_limit>    m_Limits;
        std::vector<std::string>                m_Source;       // per bone: "override (...)", "preset", "preset, frame needs confirmation", "unspecified"
        std::vector<std::string>                m_Warnings;
        std::vector<std::string>                m_Errors;       // a malformed override: the compile fails, naming the field
        int                                     m_nOverride = 0, m_nPreset = 0, m_nUnspecified = 0, m_nNeedFrame = 0, m_nDriven = 0, m_nGeneric = 0;
        xskeleton_desc::joint_profile           m_Profile = xskeleton_desc::joint_profile::NONE;      // the preset the joints without an override took
    };

    inline constexpr float deg_v = 3.14159265f / 180.0f;

    // The relaxed pose (C64) as the user edits it - degrees (swing y, swing z, twist; a hinge turns about z, so only z) - and as the joint
    // rotation J the evaluator and the ragdoll use. FIXED: always the rest.
    inline xmath::fquat RelaxedRotation(xanimation::joint_type T, const xmath::fvec3& Deg) noexcept
    {
        if (T == xanimation::joint_type::FIXED) return xmath::fquat::fromIdentity();
        if (T == xanimation::joint_type::HINGE) return xanimation::details::AxisAngle(xanimation::details::AxZ, Deg.m_Z * deg_v);
        return xanimation::details::MakeBall(Deg.m_X * deg_v, Deg.m_Y * deg_v, Deg.m_Z * deg_v);
    }
    inline xmath::fvec3 RelaxedAngles(xanimation::joint_type T, const xmath::fquat& J) noexcept
    {
        if (T == xanimation::joint_type::FIXED) return { 0, 0, 0 };
        if (T == xanimation::joint_type::HINGE) { const auto Q = xanimation::details::Canon(J); return { 0, 0, 2.0f * std::atan2(Q.m_Z, Q.m_W) / deg_v }; }
        float Sy, Sz, Tw; bool bSing; xanimation::details::SplitBall(J, Sy, Sz, Tw, bSing);
        return { Sy / deg_v, Sz / deg_v, Tw / deg_v };
    }

    // the humanoid preset version a profile pins (0: none) and its name
    inline int ProfileVersion(xskeleton_desc::joint_profile P) noexcept { return P == xskeleton_desc::joint_profile::HUMANOID_V1 ? 1 : P == xskeleton_desc::joint_profile::HUMANOID_V2 ? 2 : P == xskeleton_desc::joint_profile::HUMANOID_V3 ? 3 : P == xskeleton_desc::joint_profile::HUMANOID_V4 ? 4 : 0; }
    // Pinning happens on activation: a skeleton with limits OFF always previews the newest preset (whatever JointProfile says); turning
    // limits ON writes the newest profile into JointProfile (same undo step) and that version is used from then on until the user changes it.
    // The newest is chosen by the body: a person's, or a creature's (more than two legs, or a level back).
    struct body_rig { std::vector<std::uint8_t> m_Roles; xanimation::warp_rig m_Rig; std::vector<std::string> m_Why; };
    inline body_rig ResolveBodyRig(const xskeleton_desc::descriptor& D, const xanimation::skeleton_view& SV, std::span<const std::string_view> Names, const xanimation::pose& Rest);
    inline xskeleton_desc::joint_profile NewestProfile(const xanimation::warp_rig& Measured) noexcept { return xanimation::IsCreature(Measured) ? xskeleton_desc::joint_profile::CREATURE_V1 : xskeleton_desc::joint_profile::HUMANOID_V4; }
    inline const char* ProfileName(xskeleton_desc::joint_profile P) noexcept { const int V = ProfileVersion(P); return V == 1 ? xanimation::humanoid_v1_name_v : V == 2 ? xanimation::humanoid_v2_name_v : V == 3 ? xanimation::humanoid_v3_name_v : V == 4 ? xanimation::humanoid_v4_name_v : P == xskeleton_desc::joint_profile::CREATURE_V1 ? xanimation::creature_v1_name_v : "no profile"; }

    inline xanimation::joint_limit LimitFromOverride(const xskeleton_desc::joint_override& O, const xmath::fquat& Rest, const xmath::fquat& SuggestedFrame)
    {
        xanimation::joint_limit L;
        L.m_Type  = static_cast<xanimation::joint_type>(O.m_Geometry);
        L.m_Rest  = Rest.NormalizeSafeCopy();
        L.m_Frame = O.m_bFrameSet ? O.m_Frame : SuggestedFrame;
        if (O.m_bFrameSet && std::abs(L.m_Frame.LengthSq() - 1.0f) < 1e-2f) L.m_Frame = L.m_Frame.NormalizeCopy();
        L.m_HingeMin = O.m_HingeMin * deg_v; L.m_HingeMax = O.m_HingeMax * deg_v;
        L.m_SwingY = static_cast<xanimation::axis_motion>(O.m_SwingY); L.m_SwingZ = static_cast<xanimation::axis_motion>(O.m_SwingZ); L.m_Twist = static_cast<xanimation::axis_motion>(O.m_Twist);
        L.m_SwingCy = O.m_SwingCentre.m_X * deg_v; L.m_SwingCz = O.m_SwingCentre.m_Y * deg_v; L.m_SwingRy = O.m_SwingRadius.m_X * deg_v; L.m_SwingRz = O.m_SwingRadius.m_Y * deg_v;
        L.m_TwistCentre = O.m_TwistCentre * deg_v; L.m_TwistHalf = O.m_TwistHalf * deg_v;
        L.m_Relaxed = RelaxedRotation(L.m_Type, O.m_Relaxed); L.m_Tone = O.m_Tone;
        return L;
    }

    // the override that reproduces a limit (the geometry fields; source, review and provenance are the caller's)
    inline void SetOverrideFields(xskeleton_desc::joint_override& O, const xanimation::joint_limit& L, bool bFrameSet)
    {
        O.m_Geometry = static_cast<xskeleton_desc::joint_geometry>(L.m_Type);
        O.m_bFrameSet = bFrameSet; O.m_Frame = bFrameSet ? L.m_Frame : xmath::fquat::fromIdentity();
        O.m_HingeMin = L.m_HingeMin / deg_v; O.m_HingeMax = L.m_HingeMax / deg_v;
        O.m_SwingY = static_cast<xskeleton_desc::joint_axis>(L.m_SwingY); O.m_SwingZ = static_cast<xskeleton_desc::joint_axis>(L.m_SwingZ); O.m_Twist = static_cast<xskeleton_desc::joint_axis>(L.m_Twist);
        O.m_SwingCentre = { L.m_SwingCy / deg_v, L.m_SwingCz / deg_v }; O.m_SwingRadius = { L.m_SwingRy / deg_v, L.m_SwingRz / deg_v };
        O.m_TwistCentre = L.m_TwistCentre / deg_v; O.m_TwistHalf = L.m_TwistHalf / deg_v;
        O.m_Relaxed = RelaxedAngles(L.m_Type, L.m_Relaxed); O.m_Tone = L.m_Tone;
    }

    // what a review vouches for: the override's geometry and frame (not its review state, provenance or label)
    inline std::string ReviewHash(const xskeleton_desc::joint_override& O)
    {
        const auto S = std::format("{}|{}|{}|{:.4f},{:.4f},{:.4f},{:.4f}|{:.3f},{:.3f}|{},{},{}|{:.3f},{:.3f},{:.3f},{:.3f}|{:.3f},{:.3f}", O.m_BoneName, int(O.m_Geometry), O.m_bFrameSet
            , O.m_Frame.m_X, O.m_Frame.m_Y, O.m_Frame.m_Z, O.m_Frame.m_W, O.m_HingeMin, O.m_HingeMax, int(O.m_SwingY), int(O.m_SwingZ), int(O.m_Twist)
            , O.m_SwingCentre.m_X, O.m_SwingCentre.m_Y, O.m_SwingRadius.m_X, O.m_SwingRadius.m_Y, O.m_TwistCentre, O.m_TwistHalf);
        return std::format("{:08X}", xstrtool::CRC32(S));
    }

    inline resolution Resolve(const xskeleton_desc::descriptor& Desc, std::span<const std::string> Names, std::span<const std::int32_t> Parents, const xanimation::pose& Rest)
    {
        resolution R;
        const int N = static_cast<int>(Names.size());
        std::vector<std::string_view> Views(Names.begin(), Names.end());
        std::vector<xanimation::joint_preset_row> Rows(N);
        const xanimation::skeleton_view SV{ Parents };
        const auto Rig = xanimation::MeasuredRig(SV, ResolveBodyRig(Desc, SV, Views, Rest).m_Rig, Rest);
        R.m_Profile = Desc.m_JointLimits == xskeleton_desc::joint_limits_mode::ON ? Desc.m_JointProfile : NewestProfile(Rig);
        if (R.m_Profile == xskeleton_desc::joint_profile::CREATURE_V1) R.m_Limits = xanimation::CreatureJointPreset(SV, Views, Rest, Rig, &Rows);
        else if (const int V = ProfileVersion(R.m_Profile); V > 0) R.m_Limits = xanimation::HumanoidJointPreset(V, xanimation::skeleton_view{ Parents }, Views, Rest, &Rows);
        else { R.m_Limits.resize(N); for (int b = 0; b < N; ++b) R.m_Limits[b].m_Rest = Rest.m_Rotation[b]; }
        R.m_Source.resize(N);
        for (int b = 0; b < N; ++b)
        {
            const bool bPreset = Rows[b].m_Source == xanimation::joint_source::PRESET;
            const bool bFrame  = bPreset && R.m_Limits[b].m_Type != xanimation::joint_type::FREE && Rows[b].m_Frame == xanimation::frame_confidence::NEEDS_CONFIRMATION;
            const bool bDriven = Rows[b].m_Source == xanimation::joint_source::DRIVEN, bGeneric = Rows[b].m_Source == xanimation::joint_source::GENERIC;
            R.m_Source[b] = bPreset ? (bFrame ? "preset, frame needs confirmation" : "preset") : bDriven ? "driven (a helper the rig moves: no limit needed)" : bGeneric ? "generic (a soft default: review it)" : "unspecified";
            if (bPreset) ++R.m_nPreset; else if (bDriven) ++R.m_nDriven; else if (bGeneric) ++R.m_nGeneric; else ++R.m_nUnspecified;
            if (bFrame) ++R.m_nNeedFrame;
        }
        for (const auto& O : Desc.m_JointOverrides)
        {
            int b = -1;
            for (int i = 0; i < N; ++i) if (Names[i] == O.m_BoneName) { b = i; break; }
            if (b < 0) { R.m_Warnings.push_back(std::format("Joint override for '{}': no bone has that name (kept in the descriptor, not applied)", O.m_BoneName)); continue; }
            xanimation::frame_confidence C;
            const bool bPresetFrame = Rows[b].m_Source == xanimation::joint_source::PRESET && R.m_Limits[b].m_Type != xanimation::joint_type::FREE;
            const auto Suggested = bPresetFrame ? R.m_Limits[b].m_Frame : xanimation::SuggestFrame(Parents, Rest, b, C);
            const auto L = LimitFromOverride(O, Rest.m_Rotation[b], Suggested);
            if (const char* pErr = xanimation::Validate(L); pErr) { R.m_Errors.push_back(std::format("Joint override for '{}': {}", O.m_BoneName, pErr)); continue; }
            if (Rows[b].m_Source == xanimation::joint_source::PRESET) --R.m_nPreset; else if (Rows[b].m_Source == xanimation::joint_source::DRIVEN) --R.m_nDriven; else if (Rows[b].m_Source == xanimation::joint_source::GENERIC) --R.m_nGeneric; else --R.m_nUnspecified;
            ++R.m_nOverride;
            R.m_Limits[b] = L;
            R.m_Source[b] = std::format("override ({}{})", O.m_Source == xskeleton_desc::joint_source::FITTED ? "fitted" : O.m_Source == xskeleton_desc::joint_source::PRESET ? "preset copy" : "custom"
                                       , O.m_Review == xskeleton_desc::joint_review::REVIEWED ? ", reviewed" : O.m_Review == xskeleton_desc::joint_review::NEEDS_REVIEW ? ", needs review" : ", pending");
        }
        return R;
    }

    inline xskeleton::skeleton::joint ToRuntime(const xanimation::joint_limit& L) noexcept
    {
        xskeleton::skeleton::joint J{};
        J.m_Type = static_cast<std::uint8_t>(L.m_Type);
        J.m_SwingY = static_cast<std::uint8_t>(L.m_SwingY); J.m_SwingZ = static_cast<std::uint8_t>(L.m_SwingZ); J.m_Twist = static_cast<std::uint8_t>(L.m_Twist);
        J.m_Frame[0] = L.m_Frame.m_X; J.m_Frame[1] = L.m_Frame.m_Y; J.m_Frame[2] = L.m_Frame.m_Z; J.m_Frame[3] = L.m_Frame.m_W;
        J.m_HingeMin = L.m_HingeMin; J.m_HingeMax = L.m_HingeMax;
        J.m_SwingCy = L.m_SwingCy; J.m_SwingCz = L.m_SwingCz; J.m_SwingRy = L.m_SwingRy; J.m_SwingRz = L.m_SwingRz;
        J.m_TwistCentre = L.m_TwistCentre; J.m_TwistHalf = L.m_TwistHalf;
        return J;
    }
    // a compiled joint back into the evaluator (Rest: the bone's rest rotation from the skeleton's rest array)
    inline xanimation::joint_limit FromRuntime(const xskeleton::skeleton::joint& J, const xmath::fquat& Rest) noexcept
    {
        xanimation::joint_limit L;
        L.m_Type = static_cast<xanimation::joint_type>(J.m_Type);
        L.m_SwingY = static_cast<xanimation::axis_motion>(J.m_SwingY); L.m_SwingZ = static_cast<xanimation::axis_motion>(J.m_SwingZ); L.m_Twist = static_cast<xanimation::axis_motion>(J.m_Twist);
        L.m_Rest = Rest; L.m_Frame = xmath::fquat(J.m_Frame[0], J.m_Frame[1], J.m_Frame[2], J.m_Frame[3]);
        L.m_HingeMin = J.m_HingeMin; L.m_HingeMax = J.m_HingeMax;
        L.m_SwingCy = J.m_SwingCy; L.m_SwingCz = J.m_SwingCz; L.m_SwingRy = J.m_SwingRy; L.m_SwingRz = J.m_SwingRz;
        L.m_TwistCentre = J.m_TwistCentre; L.m_TwistHalf = J.m_TwistHalf;
        return L;
    }

    // The joint section of a descriptor as text (mode, profile, every override, every field) and back: what an undo step of a joint edit
    // stores. Its own format because the generic property snapshot skips enum fields. Floats are written shortest-exact.
    inline std::string JointState(const xskeleton_desc::descriptor& D)
    {
        std::string S = std::format("{}\t{}\n", int(D.m_JointLimits), int(D.m_JointProfile));
        auto Clean = [](std::string T) { for (auto& c : T) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return T; };
        for (const auto& O : D.m_JointOverrides)
            S += std::format("{}\t{}\t{}\t{}\t{} {} {} {}\t{} {}\t{} {} {}\t{} {} {} {}\t{} {}\t{}\t{}\t{}\t{} {} {}\t{}\n", Clean(O.m_BoneName), int(O.m_Source), int(O.m_Geometry), int(O.m_bFrameSet)
                , O.m_Frame.m_X, O.m_Frame.m_Y, O.m_Frame.m_Z, O.m_Frame.m_W, O.m_HingeMin, O.m_HingeMax, int(O.m_SwingY), int(O.m_SwingZ), int(O.m_Twist)
                , O.m_SwingCentre.m_X, O.m_SwingCentre.m_Y, O.m_SwingRadius.m_X, O.m_SwingRadius.m_Y, O.m_TwistCentre, O.m_TwistHalf, int(O.m_Review), Clean(O.m_ReviewedHash), Clean(O.m_Provenance)
                , O.m_Relaxed.m_X, O.m_Relaxed.m_Y, O.m_Relaxed.m_Z, O.m_Tone);     // the relaxed pose and tone (C64): 14 fields; 12 = older text
        for (const auto& C : D.m_PoseChecks)        // the saved test poses: CHECK lines (pins: name:mode:x y z:x y z w, ';' between)
        {
            std::string Pins;
            for (const auto& P : C.m_Pins) Pins += std::format("{}{}:{}:{} {} {}:{} {} {} {}", Pins.empty() ? "" : ";", Clean(P.m_BoneName), P.m_Mode, P.m_Position.m_X, P.m_Position.m_Y, P.m_Position.m_Z, P.m_Rotation.m_X, P.m_Rotation.m_Y, P.m_Rotation.m_Z, P.m_Rotation.m_W);
            std::string Poses;      // (its poses: bone:x y z:twist:swivel x y z[:rotate x y z w], ';' between - a 9th field; a test without poses has none)
            for (const auto& P : C.m_Steps)
            {
                Poses += std::format("{}{}:{} {} {}:{}:{} {} {} {}", Poses.empty() ? "" : ";", Clean(P.m_BoneName), P.m_Target.m_X, P.m_Target.m_Y, P.m_Target.m_Z, P.m_Twist, int(P.m_bSwivel), P.m_Swivel.m_X, P.m_Swivel.m_Y, P.m_Swivel.m_Z);
                if (P.m_bRotate) Poses += std::format(":1 {} {} {} {}", P.m_Rotation.m_X, P.m_Rotation.m_Y, P.m_Rotation.m_Z, P.m_Rotation.m_W);      // (item 3: a full rotation; absent = none, as before)
            }
            S += std::format("CHECK\t{}\t{}\t{} {} {}\t{}\t{} {} {} {}\t{}\t{}{}\n", Clean(C.m_Name), Clean(C.m_BoneName), C.m_Target.m_X, C.m_Target.m_Y, C.m_Target.m_Z, C.m_Twist
                            , int(C.m_bSwivel), C.m_Swivel.m_X, C.m_Swivel.m_Y, C.m_Swivel.m_Z, int(C.m_bPlantFeet), Pins, C.m_Steps.empty() ? std::string() : "\t" + Poses);
        }
        return S;
    }
    inline bool ApplyJointState(xskeleton_desc::descriptor& D, std::string_view S)
    {
        auto Lines = [&] { std::vector<std::string> L; std::size_t a = 0; while (a < S.size()) { auto b = S.find('\n', a); if (b == S.npos) b = S.size(); L.emplace_back(S.substr(a, b - a)); a = b + 1; } return L; }();
        if (Lines.empty()) return false;
        auto Fields = [](const std::string& L) { std::vector<std::string> F; std::size_t a = 0; while (true) { auto b = L.find('\t', a); F.push_back(L.substr(a, b == L.npos ? L.npos : b - a)); if (b == L.npos) break; a = b + 1; } return F; };
        auto Nums = [](const std::string& T) { std::vector<float> V; const char* p = T.data(); const char* e = p + T.size(); while (p < e) { while (p < e && *p == ' ') ++p; if (p >= e) break; float f = 0; auto R = std::from_chars(p, e, f); if (R.ec != std::errc{}) return std::vector<float>{}; V.push_back(f); p = R.ptr; } return V; };
        const auto H = Nums(Fields(Lines[0]).size() == 2 ? Fields(Lines[0])[0] + " " + Fields(Lines[0])[1] : "");
        if (H.size() != 2) return false;
        std::vector<xskeleton_desc::joint_override> V;
        std::vector<xskeleton_desc::pose_check> Checks;
        for (std::size_t i = 1; i < Lines.size(); ++i)
        {
            if (Lines[i].empty()) continue;
            const auto F = Fields(Lines[i]);
            if (F[0] == "CHECK")
            {
                if (F.size() != 8 && F.size() != 9) return false;
                xskeleton_desc::pose_check C; C.m_Name = F[1]; C.m_BoneName = F[2];
                const auto T = Nums(F[3]), Tw = Nums(F[4]), Sw = Nums(F[5]), Pf = Nums(F[6]);
                if (T.size() != 3 || Tw.size() != 1 || Sw.size() != 4 || Pf.size() != 1) return false;
                C.m_Target = { T[0], T[1], T[2] }; C.m_Twist = Tw[0]; C.m_bSwivel = Sw[0] != 0; C.m_Swivel = { Sw[1], Sw[2], Sw[3] }; C.m_bPlantFeet = Pf[0] != 0;
                for (std::size_t a = 0; a < F[7].size();)
                {
                    auto b = F[7].find(';', a); if (b == std::string::npos) b = F[7].size();
                    const std::string One = F[7].substr(a, b - a); a = b + 1;
                    const auto c1 = One.find(':'), c2 = One.find(':', c1 + 1), c3 = One.find(':', c2 + 1);
                    if (c1 == std::string::npos || c2 == std::string::npos || c3 == std::string::npos) return false;
                    const auto Md = Nums(One.substr(c1 + 1, c2 - c1 - 1)), Ps = Nums(One.substr(c2 + 1, c3 - c2 - 1)), Rq = Nums(One.substr(c3 + 1));
                    if (Md.size() != 1 || Ps.size() != 3 || Rq.size() != 4) return false;
                    C.m_Pins.push_back({ One.substr(0, c1), int(Md[0]), { Ps[0], Ps[1], Ps[2] }, xmath::fquat(Rq[0], Rq[1], Rq[2], Rq[3]) });
                }
                if (F.size() == 9) for (std::size_t a = 0; a < F[8].size();)
                {
                    auto b = F[8].find(';', a); if (b == std::string::npos) b = F[8].size();
                    const std::string One = F[8].substr(a, b - a); a = b + 1;
                    const auto c1 = One.find(':'), c2 = One.find(':', c1 + 1), c3 = One.find(':', c2 + 1);
                    if (c1 == std::string::npos || c2 == std::string::npos || c3 == std::string::npos) return false;
                    const auto c4 = One.find(':', c3 + 1);
                    const auto Tg = Nums(One.substr(c1 + 1, c2 - c1 - 1)), Tw2 = Nums(One.substr(c2 + 1, c3 - c2 - 1)), Sv = Nums(One.substr(c3 + 1, c4 == std::string::npos ? std::string::npos : c4 - c3 - 1));
                    const auto Ro = c4 == std::string::npos ? std::vector<float>{} : Nums(One.substr(c4 + 1));
                    if (Tg.size() != 3 || Tw2.size() != 1 || Sv.size() != 4 || (c4 != std::string::npos && Ro.size() != 5)) return false;
                    C.m_Steps.push_back({ One.substr(0, c1), { Tg[0], Tg[1], Tg[2] }, Tw2[0], Sv[0] != 0, { Sv[1], Sv[2], Sv[3] }, Ro.size() == 5 && Ro[0] != 0
                                        , Ro.size() == 5 ? xmath::fquat(Ro[1], Ro[2], Ro[3], Ro[4]) : xmath::fquat::fromIdentity() });
                }
                Checks.push_back(std::move(C));
                continue;
            }
            if (F.size() != 12 && F.size() != 14) return false;
            xskeleton_desc::joint_override O;
            const auto Fr = Nums(F[4]), Hi = Nums(F[5]), Ax = Nums(F[6]), Sw = Nums(F[7]), Tw = Nums(F[8]), Head = Nums(F[1] + " " + F[2] + " " + F[3] + " " + F[9]);
            if (Fr.size() != 4 || Hi.size() != 2 || Ax.size() != 3 || Sw.size() != 4 || Tw.size() != 2 || Head.size() != 4) return false;
            O.m_BoneName = F[0];
            O.m_Source = static_cast<xskeleton_desc::joint_source>(int(Head[0])); O.m_Geometry = static_cast<xskeleton_desc::joint_geometry>(int(Head[1])); O.m_bFrameSet = Head[2] != 0;
            O.m_Frame = xmath::fquat(Fr[0], Fr[1], Fr[2], Fr[3]);
            O.m_HingeMin = Hi[0]; O.m_HingeMax = Hi[1];
            O.m_SwingY = static_cast<xskeleton_desc::joint_axis>(int(Ax[0])); O.m_SwingZ = static_cast<xskeleton_desc::joint_axis>(int(Ax[1])); O.m_Twist = static_cast<xskeleton_desc::joint_axis>(int(Ax[2]));
            O.m_SwingCentre = { Sw[0], Sw[1] }; O.m_SwingRadius = { Sw[2], Sw[3] }; O.m_TwistCentre = Tw[0]; O.m_TwistHalf = Tw[1];
            O.m_Review = static_cast<xskeleton_desc::joint_review>(int(Head[3])); O.m_ReviewedHash = F[10]; O.m_Provenance = F[11];
            if (F.size() == 14)
            {
                const auto Rx = Nums(F[12]), To = Nums(F[13]);
                if (Rx.size() != 3 || To.size() != 1) return false;
                O.m_Relaxed = { Rx[0], Rx[1], Rx[2] }; O.m_Tone = To[0];
            }
            V.push_back(std::move(O));
        }
        D.m_JointLimits = static_cast<xskeleton_desc::joint_limits_mode>(int(H[0])); D.m_JointProfile = static_cast<xskeleton_desc::joint_profile>(int(H[1]));
        D.m_JointOverrides = std::move(V);
        D.m_PoseChecks = std::move(Checks);
        return true;
    }

    // one line per bone, degrees: what JointsInfo and JointLimits.txt show
    inline std::string Describe(const xanimation::joint_limit& L)
    {
        constexpr float D = 1.0f / deg_v;
        switch (L.m_Type)
        {
        case xanimation::joint_type::FREE:  return "free";
        case xanimation::joint_type::FIXED: return "fixed";
        case xanimation::joint_type::HINGE: return std::format("hinge {:.1f}..{:.1f}", L.m_HingeMin * D, L.m_HingeMax * D);
        default:
        {
            static constexpr const char* M[] = { "free", "limited", "locked" };
            return std::format("ball swing y {} {:.1f} r {:.1f}, z {} {:.1f} r {:.1f}; twist {} {:.1f} +- {:.1f}", M[int(L.m_SwingY)], L.m_SwingCy * D, L.m_SwingRy * D
                , M[int(L.m_SwingZ)], L.m_SwingCz * D, L.m_SwingRz * D, M[int(L.m_Twist)], L.m_TwistCentre * D, L.m_TwistHalf * D);
        }
        }
    }

    // The body roles and legs (R187/R188): Auto guesses them (names, else shape - as before); Custom takes the descriptor's Limbs list as it
    // is (nothing guessed; empty = no legs). The compiler and the editor both call this, so the editor and Play agree. Why: limbs not used.
    inline body_rig ResolveBodyRig(const xskeleton_desc::descriptor& D, const xanimation::skeleton_view& SV, std::span<const std::string_view> Names, const xanimation::pose& Rest)
    {
        body_rig B; B.m_Roles = xanimation::BodyRoles(SV, Names, Rest);
        if (D.m_LimbSetup != xskeleton_desc::limb_setup::CUSTOM)
        {
            B.m_Rig = xanimation::FindWarpRig(SV, B.m_Roles, &Rest);
            // the guess (arms that stand on the ground, legs by shape) written into the roles: the compiled roles are the whole answer, so Play
            // (xanimation::MakeSkeleton) does not guess again - it re-guessed from the rest pose and put back an arm a Custom list had left
            // out (gate 3, ren's right hand planted in Play, 2026-12-01)
            for (const auto& L : B.m_Rig.m_Legs)
            {
                B.m_Roles[std::size_t(L.m_Thigh)] = std::uint8_t(xanimation::bone_slot::THIGH);
                B.m_Roles[std::size_t(L.m_Calf)]  = std::uint8_t(xanimation::bone_slot::CALF);
                B.m_Roles[std::size_t(L.m_Foot)]  = std::uint8_t(xanimation::bone_slot::FOOT);
            }
            // (a tail its shape does not give away, a monkey's that stands upright: by its name)
            if (B.m_Rig.m_Hips >= 0)
            {
                xanimation::details::rigid_worlds W; xanimation::details::Worlds(SV, Rest, W);
                if (xanimation::FindTail(SV, xanimation::MeasuredRig(SV, B.m_Rig, Rest), W.m_P, B.m_Roles).empty()) for (const int b : xanimation::NamedTail(SV, Names, B.m_Rig.m_Hips)) B.m_Roles[std::size_t(b)] = std::uint8_t(xanimation::bone_slot::TAIL);
            }
            return B;
        }
        std::vector<xanimation::limb_def> L; L.reserve(D.m_Limbs.size());
        using use = xskeleton_desc::limb_use; using slot = xanimation::bone_slot;
        for (const auto& E : D.m_Limbs) L.push_back({ E.m_Start, E.m_End, E.m_Use == use::PLANT, E.m_Use == use::TAIL ? slot::TAIL : E.m_Use == use::EAR ? slot::EAR : E.m_Use == use::NONE ? slot::PLAIN : slot::NONE });
        B.m_Why = xanimation::ApplyLimbs(B.m_Roles, SV, Names, D.m_BodyBone, L);
        B.m_Rig = xanimation::FindWarpRig(SV, B.m_Roles);       // (no rest: nothing guessed by shape)
        return B;
    }

    // The ears among rows that somebody just made: which is the left one and which the right, from where they stand on the head
    inline void NameEars(std::vector<xskeleton_desc::limb>& L, const xanimation::skeleton_view& SV, std::span<const std::string_view> Names, const xanimation::pose& Rest, const std::string& Body)
    {
        xskeleton_desc::descriptor D; D.m_LimbSetup = xskeleton_desc::limb_setup::CUSTOM; D.m_BodyBone = Body; D.m_Limbs = L; const auto B = ResolveBodyRig(D, SV, Names, Rest); const auto Rig = xanimation::MeasuredRig(SV, B.m_Rig, Rest);
        for (const auto& E : xanimation::FindMoodBody(SV, xanimation::FindLookAtChain(SV, B.m_Roles, Rig, Rest), Rig, Rest, B.m_Roles).m_Ears)
            for (auto& O : L) if (O.m_Use == xskeleton_desc::limb_use::EAR && O.m_Start == Names[std::size_t(E.m_Bone)]) O.m_Name = E.m_Side > 0 ? "Left ear" : "Right ear";
    }

    // The limbs in use, as rows of the list: Custom, its rows; Auto, the guessed legs; and in both the tail and the ears Play finds by itself where no row names one
    // (xanimation::MakeSkeleton does the same with the compiled roles). What an editor shows, and what it writes down when somebody changes one of them
    inline std::vector<xskeleton_desc::limb> UsedLimbs(const xskeleton_desc::descriptor& D, const xanimation::skeleton_view& SV, std::span<const std::string_view> Names, const xanimation::pose& Rest, body_rig& B, std::string& Body)
    {
        using use = xskeleton_desc::limb_use; const bool bCustom = D.m_LimbSetup == xskeleton_desc::limb_setup::CUSTOM; std::vector<xskeleton_desc::limb> L; if (bCustom) L = D.m_Limbs;
        const auto N = [&](int b) { return std::string(Names[std::size_t(b)]); }; const auto Has = [&](use U) { return bCustom && std::ranges::any_of(D.m_Limbs, [&](const auto& E) { return E.m_Use == U; }); };
        B = ResolveBodyRig(D, SV, Names, Rest); Body = bCustom ? D.m_BodyBone : B.m_Rig.valid() ? N(B.m_Rig.m_Hips) : std::string();
        if (!bCustom) for (const auto& G : B.m_Rig.m_Legs) L.push_back({ .m_Name = std::format("Leg {}", L.size() + 1), .m_Start = N(G.m_Thigh), .m_End = N(G.m_Foot), .m_Use = use::PLANT });
        const auto Rig = xanimation::MeasuredRig(SV, B.m_Rig, Rest); xanimation::details::rigid_worlds W; xanimation::details::Worlds(SV, Rest, W);
        if (!Has(use::TAIL)) if (const auto T = xanimation::FindTail(SV, Rig, W.m_P, B.m_Roles); T.size() > 1) L.push_back({ .m_Name = "Tail", .m_Start = N(T.front()), .m_End = N(T.back()), .m_Use = use::TAIL });
        if (!Has(use::EAR))  for (const auto& E : xanimation::FindMoodBody(SV, xanimation::FindLookAtChain(SV, B.m_Roles, Rig, Rest), Rig, Rest, B.m_Roles).m_Ears) L.push_back({ .m_Name = E.m_Side > 0 ? "Left ear" : "Right ear", .m_Start = N(E.m_Bone), .m_End = N(E.m_Tip), .m_Use = use::EAR });
        return L;
    }
}
#endif
