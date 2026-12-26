#include <unordered_set>
#include "xskeleton_compiler.h"

#include "dependencies/xraw3d/source/xraw3d.h"
#include "dependencies/xraw3d/source/details/xraw3d_assimp_import_v3.h"

#include "dependencies/xstrtool/source/xstrtool.h"

#include "../xskeleton_descriptor.h"
#include "../xskeleton.h"
#include "../xskeleton_details.h"
#include "../xskeleton_bone_manifest.h"
#include "xskeleton_merge.h"
#include "../xskeleton_joints.h"

#include "dependencies/xproperty/source/xcore/my_properties.cpp"
#include "dependencies/xmath/source/bridge/xmath_to_xproperty.h"

#include <fstream>
#include <filesystem>
#include <unordered_map>
#include <algorithm>
#include <cctype>

namespace xskeleton_compiler
{
    struct implementation : xskeleton_compiler::instance
    {
        //--------------------------------------------------------------------------------------

        implementation()
        {
            m_FinalSkeleton.Initialize();
        }

        //--------------------------------------------------------------------------------------
        //--------------------------------------------------------------------------------------

        xerr LoadRaw(const std::wstring_view Path)
        {
            xraw3d::assimp_v3::importer           Importer;
            xraw3d::assimp_v3::importer::settings Settings;

            Settings.m_bStaticGeometry = false;
            Settings.m_pSkeleton       = &m_Skeleton;
            xraw3d::geom Geom;                                      // R170: the meshes too - which bones their vertices are weighted to (Bone vs Rig)
            Settings.m_pGeom                  = &Geom;
            Settings.m_bGenerateTBNInformation = false;
            Settings.m_bGenerateNormals       = false;
            xraw3d::assimp_v3::importer::anim_list Anims;        // R170: the file's clips too - a skinned bone no clip moves is Virtual
            Settings.m_pAnims                 = &Anims;
            xraw3d::assimp_v3::units Units;
            Settings.m_pUnits                 = &Units;

            if (auto Err = Importer.Import(Path, Settings); Err)
                return xerr::create_f<state, "Failed to import the asset">(Err);
            if (const auto Text = xskeleton_desc::merge::ApplyUnits(m_Descriptor, xraw3d::assimp_v3::ResolveUnits(Units, Geom.m_Vertex, xskeleton_desc::merge::largest_character_v)); !Text.empty())
                LogMessage(xresource_pipeline::msg_type::INFO, std::string(Text));

            m_Weighted.clear();
            for (const auto& V : Geom.m_Vertex)
                for (int j = 0; j < int(V.m_nWeights) && j < int(std::size(V.m_Weight)); ++j)
                    if (V.m_Weight[j].m_Weight > 0.0f && V.m_Weight[j].m_iBone >= 0 && V.m_Weight[j].m_iBone < int(Geom.m_Bone.size()))
                        m_Weighted.insert(Geom.m_Bone[std::size_t(V.m_Weight[j].m_iBone)].m_Name);
            LogMessage(xresource_pipeline::msg_type::INFO, std::format("Skin weights: {} bones move vertices{}", m_Weighted.size(), m_Weighted.empty() ? " (no meshes or no weights in the file: Bone vs Rig unknown)" : ""));

            if (!m_Descriptor.m_AnimationAsset.empty())          // (the descriptor's AnimationAsset: more clips to tell Bone from Virtual)
            {
                xraw3d::assimp_v3::importer            Imp2;
                xraw3d::assimp_v3::importer::settings  S2;
                xraw3d::assimp_v3::importer::anim_list More;
                S2.m_bStaticGeometry = false; S2.m_pAnims = &More;
                if (auto Err = Imp2.Import(std::format(L"{}/{}", m_ProjectPaths.m_Project, m_Descriptor.m_AnimationAsset), S2); Err)
                    LogMessage(xresource_pipeline::msg_type::WARNING, "AnimationAsset could not be imported: its clips are not used for the bone kinds");
                else Anims.insert(Anims.end(), std::make_move_iterator(More.begin()), std::make_move_iterator(More.end()));
            }
            m_Animated.clear(); m_nClips = 0;
            for (const auto& A : Anims)
            {
                if (A.m_nFrames < 2 || A.m_Bone.empty()) continue;
                ++m_nClips;
                const std::size_t nB = A.m_Bone.size();
                for (std::size_t b = 0; b < nB; ++b)
                {
                    if (m_Animated.count(A.m_Bone[b].m_Name)) continue;
                    const auto& K0 = A.m_KeyFrame[b];
                    for (int f = 1; f < A.m_nFrames; ++f)
                    {
                        const auto& K = A.m_KeyFrame[std::size_t(f) * nB + b];
                        const float dP = (K.m_Position - K0.m_Position).Length(), dS = (K.m_Scale - K0.m_Scale).Length();
                        const float Dot = std::abs(K.m_Rotation.m_X * K0.m_Rotation.m_X + K.m_Rotation.m_Y * K0.m_Rotation.m_Y + K.m_Rotation.m_Z * K0.m_Rotation.m_Z + K.m_Rotation.m_W * K0.m_Rotation.m_W);
                        if (dP > 1e-5f || dS > 1e-5f || Dot < 1.0f - 1e-6f) { m_Animated.insert(A.m_Bone[b].m_Name); break; }
                    }
                }
            }
            LogMessage(xresource_pipeline::msg_type::INFO, std::format("Clips in the file: {} ({} bones move in them){}", m_nClips, m_Animated.size(), m_nClips ? "" : " - Bone vs Virtual unknown"));

            return {};
        }

        //--------------------------------------------------------------------------------------
        // The root's LOCAL translation/rotation/scale is the only place the correction needs to be
        // applied directly for the FROZEN/rest pose - every descendant inherits it for free through
        // the normal parent-multiply FK chain when that pose gets reconstructed.
        //
        // m_BindMatrixInv does NOT get that same free ride: it's each bone's own WORLD-space bind
        // inverse (used directly for skinning/the BIND pose view, never recomposed through the
        // hierarchy at runtime), so prepending an outer transform above the root leaves every OTHER
        // bone's world bind pose exactly where it was. Only the root's own inverse was being
        // corrected here, leaving the BIND pose - and the root-sphere/framing radius derived from it -
        // still reflecting the un-transformed asset for every bone below the root while the FROZEN
        // pose (and the rest of the UI) had already moved on: the visible symptom was a correctly
        // shrunk/repositioned skeleton with a wildly oversized root sphere, since its size is derived
        // from the overall bounding radius across BOTH pose views.
        // The frozen pose is put in the engine's space by the two corrections of the descriptor, the PostTransform first, then the PreTransform.
        //  - the PreTransform (scale/pivot of the import) moves everything of the skeleton: its rest pose AND the bind data the skins are bound with (the inverse bind
        //    matrices); the skins follow it (their vertices take it too);
        //  - the PostTransform (the model was rotated while it was animated) is for what lives in the space of the animation: the frozen pose (the rest of the root) and
        //    the root of every clip, which take it in the same way (the manifest carries it). It does not touch the bind data nor the skins: where the skin is bound is
        //    where the mesh is, the correction is only between that and the rest/animation space.
        void ApplyPreTransform()
        {
            ApplyTransform(m_Descriptor.m_PostTransform, false);
            ApplyTransform(m_Descriptor.m_PreTransform,  true);
        }

        void ApplyTransform(const xskeleton_desc::transform& PT, bool bAlsoTheBindData)
        {
            if (   PT.m_Scale       == xmath::fvec3::fromOne()
                && PT.m_Rotation    == xmath::fvec3::fromZero()
                && PT.m_Translation == xmath::fvec3::fromZero() )
                return;

            xmath::radian3 Rot;
            Rot.m_Roll  = xmath::radian{ xmath::DegToRad(PT.m_Rotation.m_Z) };
            Rot.m_Pitch = xmath::radian{ xmath::DegToRad(PT.m_Rotation.m_X) };
            Rot.m_Yaw   = xmath::radian{ xmath::DegToRad(PT.m_Rotation.m_Y) };

            const xmath::fquat PreQuat(Rot);

            // fmat4's 3-arg ctor is (scale, rotation, translation) despite the header's parameter
            // names claiming (translation, rotation, scale) - verified against the .inl implementation.
            const xmath::fmat4 M(PT.m_Scale, PreQuat, PT.m_Translation);
            const xmath::fmat4 MInv = M.Inverse();

            for (auto& Bone : m_Skeleton.m_Bone)
            {
                // Every bone with REAL bind data shifts its world bind inverse by the same outer M,
                // root or not - but an identity m_BindMatrixInv is a SENTINEL meaning "this bone never
                // had real skin data, fall back to the rest-pose FK chain instead" (see
                // ComputeBoneWorldsAndFraming in the editor). Multiplying that identity by MInv turns
                // it into a plausible-looking but meaningless matrix, silently breaking the sentinel:
                // every such bone then reported the SAME single point (wherever M places the origin)
                // as its BIND position instead of falling back, producing the degenerate/collapsed
                // geometry seen in the BIND pose view.
                if (bAlsoTheBindData && !Bone.m_BindMatrixInv.isIdentity())
                    Bone.m_BindMatrixInv = Bone.m_BindMatrixInv * MInv;

                if (Bone.m_iParent != -1) continue;

                Bone.m_BindTranslation = M * Bone.m_BindTranslation;
                Bone.m_BindRotation    = PreQuat * Bone.m_BindRotation;
                Bone.m_BindScale       = PT.m_Scale * Bone.m_BindScale;
            }
        }

        // The merge of the import with the descriptor's overrides: xskeleton_merge.h (the skin compiler makes the same bone list)
        using merged_bone = xskeleton_desc::merge::merged_bone;

        //--------------------------------------------------------------------------------------
        // LOD L is active for bones[0, OutCounts[L]) - the bound is just "how many bones have an
        // LOD level <= L", since the list is already sorted by ascending LOD level.
        void BuildLODTable(const std::vector<merged_bone>& Bones, std::vector<std::uint16_t>& OutCounts)
        {
            int MaxLevel = 0;
            for (auto& B : Bones) MaxLevel = std::max(MaxLevel, B.m_LODLevel);

            OutCounts.resize(MaxLevel + 1);
            for (int L = 0; L <= MaxLevel; ++L)
            {
                int Count = 0;
                for (auto& B : Bones) if (B.m_LODLevel <= L) ++Count;
                OutCounts[L] = static_cast<std::uint16_t>(Count);
            }
        }

        //--------------------------------------------------------------------------------------
        // Each mask group becomes one dense, fixed-point [0,1] weight per bone in this skeleton.
        // A mask entry naming a bone that no longer exists (deleted, renamed, typo) is a warning,
        // not a hard failure - the rest of the group still compiles.
        void BuildMasks(const std::vector<merged_bone>& Bones, const std::unordered_map<std::string, int>& NameToIndex)
        {
            m_FinalSkeleton.m_nMaskGroups = static_cast<std::uint16_t>(m_Descriptor.m_MaskGroups.size());
            if (m_FinalSkeleton.m_nMaskGroups == 0) return;

            m_FinalSkeleton.m_pMaskGroups = new xskeleton::skeleton::mask_group[m_FinalSkeleton.m_nMaskGroups];
            m_FinalSkeleton.m_pMasks      = new xskeleton::skeleton::mask[static_cast<std::size_t>(m_FinalSkeleton.m_nMaskGroups) * Bones.size()];

            for (int g = 0; g < static_cast<int>(m_Descriptor.m_MaskGroups.size()); ++g)
            {
                auto& Group = m_Descriptor.m_MaskGroups[g];
                m_FinalSkeleton.m_pMaskGroups[g].m_NameHash = xstrtool::CRC32(Group.m_Name);

                auto* pWeights = m_FinalSkeleton.m_pMasks + static_cast<std::size_t>(g) * Bones.size();
                for (std::size_t b = 0; b < Bones.size(); ++b) pWeights[b].m_Mask = 0;

                for (auto& Entry : Group.m_Entries)
                {
                    auto It = NameToIndex.find(Entry.m_BoneName);
                    if (It == NameToIndex.end())
                    {
                        LogMessage(xresource_pipeline::msg_type::WARNING
                            , std::format("Mask group '{}' references unknown bone '{}'", Group.m_Name, Entry.m_BoneName));
                        continue;
                    }

                    const float W = std::clamp(Entry.m_Weight, 0.0f, 1.0f);
                    pWeights[It->second].m_Mask = static_cast<std::uint16_t>(std::lround(W * 65535.0f));
                }
            }
        }

        //--------------------------------------------------------------------------------------

        xerr BuildFinalSkeleton()
        {
            std::vector<merged_bone> Bones;
            if (auto Err = xskeleton_desc::merge::BuildMergedBones<state>(m_Descriptor, m_Skeleton, Bones, [&](std::string Text) { LogMessage(xresource_pipeline::msg_type::WARNING, std::move(Text)); }, &m_DropRig); Err) return Err;

            std::vector<std::uint32_t> Hashes;
            if (auto Err = xskeleton_desc::merge::AssignNameHashesAndCheckCollisions<state>(Bones, Hashes); Err) return Err;

            // Export the final, post-merge bone order/hashes for downstream plugins (e.g.
            // xanim_package.plugin) that need to bind data to this exact layout without reading our
            // compiled binary - see xskeleton_bone_manifest.h and onCompile()'s AnimPackage.txt write.
            xskeleton_desc::merge::FillManifest(m_Descriptor, Bones, Hashes, m_BoneManifest);
            m_BoneManifest.m_IKExclude.clear();     // R203: Exclude from IK, the bones that are here (a stale name is dropped with a warning)
            for (const auto& X : m_Descriptor.m_IKExclude)
                if (std::any_of(Bones.begin(), Bones.end(), [&](const auto& B) { return B.m_Name == X; })) m_BoneManifest.m_IKExclude.push_back(X);
                else LogMessage(xresource_pipeline::msg_type::WARNING, std::format("Exclude from IK: no bone '{}' (ignored)", X));
            if (!m_BoneManifest.m_IKExclude.empty()) LogMessage(xresource_pipeline::msg_type::INFO, std::format("Exclude from IK: {} bones the full-body IK leaves still", m_BoneManifest.m_IKExclude.size()));

            std::vector<std::uint16_t> LODCounts;
            BuildLODTable(Bones, LODCounts);

            std::unordered_map<std::string, int> NameToIndex;
            for (int i = 0; i < static_cast<int>(Bones.size()); ++i) NameToIndex[Bones[i].m_Name] = i;

            m_FinalSkeleton.m_nBones     = static_cast<std::uint16_t>(Bones.size());
            m_FinalSkeleton.m_pBones     = new xskeleton::skeleton::bone[Bones.size()];
            m_FinalSkeleton.m_pBoneNames = new xskeleton::skeleton::name[Bones.size()];
            m_FinalSkeleton.m_pBoneRests = new xskeleton::skeleton::rest[Bones.size()];

            for (int i = 0; i < static_cast<int>(Bones.size()); ++i)
            {
                auto& Src = Bones[i];

                m_FinalSkeleton.m_pBones[i].m_InvBindPose = Src.m_InvBindPose;
                m_FinalSkeleton.m_pBones[i].m_iParent     = static_cast<std::int16_t>(Src.m_iParent);
                m_FinalSkeleton.m_pBones[i].m_Flags       = Src.m_Flags;

                m_FinalSkeleton.m_pBoneNames[i].m_NameHash = Hashes[i];

                m_FinalSkeleton.m_pBoneRests[i].m_RestPose.m_Scale    = Src.m_BindScale;
                m_FinalSkeleton.m_pBoneRests[i].m_RestPose.m_Rotation = Src.m_BindRotation;
                m_FinalSkeleton.m_pBoneRests[i].m_RestPose.m_Position = Src.m_BindTranslation;
            }

            m_FinalSkeleton.m_nLODs        = static_cast<std::uint16_t>(LODCounts.size());
            m_FinalSkeleton.m_pLODBoneCount = new std::uint16_t[LODCounts.size()];
            std::copy(LODCounts.begin(), LODCounts.end(), m_FinalSkeleton.m_pLODBoneCount);

            BuildMasks(Bones, NameToIndex);

            if (auto Err = BuildJoints(Bones); Err) return Err;

            BuildMirror(Bones);
            BuildRoles(Bones);

            return {};
        }

        //--------------------------------------------------------------------------------------
        // The mirror table (a clip played mirrored at runtime: no second clip). Pairs by name (xanimation::FindMirrorBone), the plane from the
        // character's facing; an asymmetric hierarchy gets no table (a note says why) - mirroring is then unavailable, nothing else changes.
        void BuildMirror(const std::vector<merged_bone>& Bones)
        {
            const int N = static_cast<int>(Bones.size());
            std::vector<std::string_view> Names(N); std::vector<std::int32_t> Parents(N), Mirror(N); xanimation::pose Rest; Rest.resize(N);
            for (int i = 0; i < N; ++i)
            {
                Names[i] = Bones[i].m_Name; Parents[i] = Bones[i].m_iParent;
                Rest.m_Position[i] = Bones[i].m_BindTranslation; Rest.m_Rotation[i] = Bones[i].m_BindRotation.NormalizeSafeCopy(); Rest.m_Scale[i] = Bones[i].m_BindScale;
            }
            const xanimation::skeleton_view SV{ Parents };
            int nPairs = 0;
            for (int i = 0; i < N; ++i) { const int m = xanimation::FindMirrorBone(Names, i); Mirror[i] = m < 0 ? i : m; nPairs += m > i; }
            float Worst = 0;
            const xmath::fvec3 Normal = xanimation::MirrorNormalFromPairs(SV, Mirror, Rest, &Worst);
            xanimation::mirror_table T;
            if (auto E = xanimation::BuildMirrorTable(SV, Mirror, Rest, Normal, T); !E.empty() || nPairs == 0)
            {
                LogMessage(xresource_pipeline::msg_type::INFO, nPairs == 0 ? std::string("Mirror: no left/right bone pairs by name, no mirror table") : std::format("Mirror: no table ({})", E));
                return;
            }
            m_FinalSkeleton.m_nMirror = static_cast<std::uint16_t>(N);
            m_FinalSkeleton.m_pMirror = new std::int16_t[N];
            for (int i = 0; i < N; ++i) m_FinalSkeleton.m_pMirror[i] = static_cast<std::int16_t>(Mirror[i]);
            m_FinalSkeleton.m_MirrorNormal[0] = Normal.m_X; m_FinalSkeleton.m_MirrorNormal[1] = Normal.m_Y; m_FinalSkeleton.m_MirrorNormal[2] = Normal.m_Z;
            LogMessage(xresource_pipeline::msg_type::INFO, std::format("Mirror: {} left/right pairs, plane normal ({:.3f}, {:.3f}, {:.3f}), rest symmetric to {:.2f} mm", nPairs, Normal.m_X, Normal.m_Y, Normal.m_Z, Worst * 1000.0f));
        }

        //--------------------------------------------------------------------------------------
        // Each bone's role in the body (xanimation::BodyRoles: hips, spine, thigh, calf, foot... by name) for what the runtime moves on its own:
        // stride/orientation warping and foot IK (K2/K3). No hips or no leg found: no array (an info line); nothing else changes.
        void BuildRoles(const std::vector<merged_bone>& Bones)
        {
            const int N = static_cast<int>(Bones.size());
            std::vector<std::string_view> Names(N); std::vector<std::int32_t> Parents(N); xanimation::pose Rest; Rest.resize(N);
            for (int i = 0; i < N; ++i)
            {
                Names[i] = Bones[i].m_Name; Parents[i] = Bones[i].m_iParent;
                Rest.m_Position[i] = Bones[i].m_BindTranslation; Rest.m_Rotation[i] = Bones[i].m_BindRotation.NormalizeSafeCopy(); Rest.m_Scale[i] = Bones[i].m_BindScale;
            }
            const xanimation::skeleton_view SV{ Parents };
            const auto Body = xskeleton_joints::ResolveBodyRig(m_Descriptor, SV, Names, Rest);     // (Auto: names, else shape; Custom: the Limbs list)
            const auto& Roles = Body.m_Roles; const auto& Rig = Body.m_Rig;
            for (const auto& W : Body.m_Why) LogMessage(xresource_pipeline::msg_type::WARNING, "Limbs: " + W);
            const bool bHead = std::ranges::any_of(Roles, [](std::uint8_t r) { using s = xanimation::bone_slot; return r == std::uint8_t(s::HEAD) || r == std::uint8_t(s::TAIL) || r == std::uint8_t(s::EAR) || r == std::uint8_t(s::PLAIN); });
            if (!Rig.valid() && !bHead)
            {
                LogMessage(xresource_pipeline::msg_type::INFO, "Body roles: no hips with legs (by name or by shape) and no head: no warping, foot IK or look-at at runtime");
                return;
            }
            if (!Rig.valid())       // (a legless body - a snake: its head and spine roles kept for the look-at, the lean and the springs)
            {
                m_FinalSkeleton.m_nRoles = static_cast<std::uint16_t>(N);
                m_FinalSkeleton.m_pRoles = new std::uint8_t[N];
                std::copy(Roles.begin(), Roles.end(), m_FinalSkeleton.m_pRoles); m_BoneManifest.m_Roles.assign(Roles.begin(), Roles.end());     // (the anim package's compiler reads the same roles)
                LogMessage(xresource_pipeline::msg_type::INFO, "Body roles: no legs (a legless body); the head and spine roles kept for the look-at, lean and springs");
                return;
            }
            m_FinalSkeleton.m_nRoles = static_cast<std::uint16_t>(N);
            m_FinalSkeleton.m_pRoles = new std::uint8_t[N];
            std::copy(Roles.begin(), Roles.end(), m_FinalSkeleton.m_pRoles); m_BoneManifest.m_Roles.assign(Roles.begin(), Roles.end());     // (the anim package's compiler reads the same roles)
            std::string Legs; for (const auto& L : Rig.m_Legs) Legs += std::format(" {}>{}>{}", Names[L.m_Thigh], Names[L.m_Calf], Names[L.m_Foot]);
            int nTail = 0, iTail = -1; for (int i = 0; i < N; ++i) if (Roles[std::size_t(i)] == std::uint8_t(xanimation::bone_slot::TAIL)) { if (!nTail++) iTail = i; }
            LogMessage(xresource_pipeline::msg_type::INFO, std::format("Body roles: hips {}, {} legs:{}; {} spine bones{}", Names[Rig.m_Hips], Rig.m_Legs.size(), Legs, Rig.m_Spine.size(), nTail ? std::format("; a tail of {} bones from {}", nTail, Names[std::size_t(iTail)]) : std::string()));
        }

        //--------------------------------------------------------------------------------------
        // The joint limits (Off: no array, every joint free as before). A readable report next to the log: JointLimits.txt.
        xerr BuildJoints(const std::vector<merged_bone>& Bones)
        {
            if (m_Descriptor.m_JointLimits != xskeleton_desc::joint_limits_mode::ON)
            {
                if (!m_Descriptor.m_JointOverrides.empty())
                    LogMessage(xresource_pipeline::msg_type::INFO, std::format("Joint limits are off: {} joint overrides kept in the descriptor, not compiled", m_Descriptor.m_JointOverrides.size()));
                return {};
            }
            const int N = static_cast<int>(Bones.size());
            std::vector<std::string> Names(N); std::vector<std::int32_t> Parents(N); xanimation::pose Rest; Rest.resize(N);
            for (int i = 0; i < N; ++i)
            {
                Names[i] = Bones[i].m_Name; Parents[i] = Bones[i].m_iParent;
                Rest.m_Position[i] = Bones[i].m_BindTranslation; Rest.m_Rotation[i] = Bones[i].m_BindRotation.NormalizeSafeCopy(); Rest.m_Scale[i] = Bones[i].m_BindScale;
            }
            const auto R = xskeleton_joints::Resolve(m_Descriptor, Names, Parents, Rest);
            for (const auto& W : R.m_Warnings) LogMessage(xresource_pipeline::msg_type::WARNING, W);
            if (!R.m_Errors.empty())
            {
                for (const auto& E : R.m_Errors) LogMessage(xresource_pipeline::msg_type::ERROR, E);
                return xerr::create_f<state, "Malformed joint override">();
            }
            m_FinalSkeleton.m_nJoints = static_cast<std::uint16_t>(N);
            m_FinalSkeleton.m_pJoints = new xskeleton::skeleton::joint[N];
            for (int i = 0; i < N; ++i) m_FinalSkeleton.m_pJoints[i] = xskeleton_joints::ToRuntime(R.m_Limits[i]);
            // the same limits in the manifest: an anim package's baked IK keys respect them (C59)
            m_BoneManifest.m_Joints.resize(N);
            for (int i = 0; i < N; ++i)
            {
                const auto& J = m_FinalSkeleton.m_pJoints[i]; auto& E = m_BoneManifest.m_Joints[i];
                E = { .m_Type = J.m_Type, .m_SwingY = J.m_SwingY, .m_SwingZ = J.m_SwingZ, .m_Twist = J.m_Twist
                    , .m_FrameX = J.m_Frame[0], .m_FrameY = J.m_Frame[1], .m_FrameZ = J.m_Frame[2], .m_FrameW = J.m_Frame[3]
                    , .m_HingeMin = J.m_HingeMin, .m_HingeMax = J.m_HingeMax, .m_SwingCy = J.m_SwingCy, .m_SwingCz = J.m_SwingCz
                    , .m_SwingRy = J.m_SwingRy, .m_SwingRz = J.m_SwingRz, .m_TwistCentre = J.m_TwistCentre, .m_TwistHalf = J.m_TwistHalf };
                // the relaxed pose (C64) is not in the runtime joint (no reader yet): the manifest takes it from the resolved limit
                const auto& Rx = R.m_Limits[i].m_Relaxed;
                E.m_RelaxedX = Rx.m_X; E.m_RelaxedY = Rx.m_Y; E.m_RelaxedZ = Rx.m_Z; E.m_RelaxedW = Rx.m_W; E.m_Tone = R.m_Limits[i].m_Tone;
            }
            LogMessage(xresource_pipeline::msg_type::INFO, std::format("Joint limits on ({}): {} from overrides, {} from the preset ({} frames need confirmation), {} unspecified (free)"
                , xskeleton_joints::ProfileName(m_Descriptor.m_JointProfile), R.m_nOverride, R.m_nPreset, R.m_nNeedFrame, R.m_nUnspecified));

            constexpr float D = 180.0f / 3.14159265f;
            std::string Txt = "# Joint limits as compiled (degrees). Ball: swing centre/radius (y, z), twist centre +- half. Hinge: min..max about the frame's z.\n# bone\tsource\tgeometry\tlimits\n";
            static constexpr const char* Types[] = { "free", "fixed", "hinge", "ball" };
            for (int i = 0; i < N; ++i)
            {
                const auto& L = R.m_Limits[i];
                std::string Lim;
                if (L.m_Type == xanimation::joint_type::HINGE) Lim = std::format("{:.1f}..{:.1f}", L.m_HingeMin * D, L.m_HingeMax * D);
                if (L.m_Type == xanimation::joint_type::BALL)  Lim = std::format("swing {:.1f},{:.1f} r {:.1f},{:.1f}  twist {:.1f} +- {:.1f}", L.m_SwingCy * D, L.m_SwingCz * D, L.m_SwingRy * D, L.m_SwingRz * D, L.m_TwistCentre * D, L.m_TwistHalf * D);
                if (const auto Rx = xskeleton_joints::RelaxedAngles(L.m_Type, L.m_Relaxed); Rx.LengthSq() > 1e-6f || L.m_Tone != 1.0f)
                    Lim += std::format("  relaxed {:.1f},{:.1f},{:.1f} tone {:.2f}", Rx.m_X, Rx.m_Y, Rx.m_Z, L.m_Tone);
                Txt += std::format("{}\t{}\t{}\t{}\n", Names[i], R.m_Source[i], Types[static_cast<int>(L.m_Type)], Lim);
            }
            { std::FILE* f = nullptr; if (_wfopen_s(&f, std::format(L"{}\\JointLimits.txt", m_ResourceLogPath).c_str(), L"wb") == 0 && f) { std::fwrite(Txt.data(), 1, Txt.size(), f); std::fclose(f); } }      // (Windows-only: its own _s form)
            return {};
        }

        //--------------------------------------------------------------------------------------
        // Editor-facing view of what was actually imported - unaffected by descriptor overrides,
        // since it's meant to show the raw truth of the source asset, not the curated result.
        void ComputeDetailStructure()
        {
            m_Details.m_BoneList.clear();
            for (auto& B : m_Skeleton.m_Bone)
                m_Details.m_BoneList.push_back(B.m_Name);
            m_Details.m_NumBones = static_cast<int>(m_Skeleton.m_Bone.size());

            std::unordered_map<std::string, std::string> DroppedBy;      // (bone -> the skeleton rule that leaves it out: written to details for the editor)
            // R170: the automatic kind of every imported bone, from the file's skin weights: it moves vertices = Bone (not 'or bones under it do':
            // ARP hangs every deform bone under c_traj, which made the rig a Bone); unweighted with children = Rig; else (an unweighted end bone, or no weights in the
            // file at all) = Unknown. The editor shows it under Auto; a Kind set in the descriptor always wins (the user has the last word).
            {
                const int n = int(m_Skeleton.m_Bone.size());
                std::vector<std::uint8_t> Deform(n, 0), Below(n, 0), Kids(n, 0);
                for (int i = 0; i < n; ++i) Deform[i] = m_Weighted.count(m_Skeleton.m_Bone[i].m_Name) != 0;
                for (int i = 0; i < n; ++i) if (const int p = m_Skeleton.m_Bone[i].m_iParent; p >= 0 && p < n) ++Kids[p];
                for (bool bChanged = true; bChanged; )         // (parents are not always before their children in an import: settle)
                {
                    bChanged = false;
                    for (int i = 0; i < n; ++i) if (const int p = m_Skeleton.m_Bone[i].m_iParent; p >= 0 && p < n && (Deform[i] | Below[i]) && !Below[p]) { Below[p] = 1; bChanged = true; }
                }
                m_Details.m_AutoKinds.clear();
                for (int i = 0; i < n; ++i)
                    m_Details.m_AutoKinds.push_back(m_Weighted.empty() ? "Unknown"
                                                  : Deform[i] ? (m_nClips && !m_Animated.count(m_Skeleton.m_Bone[i].m_Name) ? "Virtual" : "Bone")     // (skinned: no clip moves it = Virtual; no clips: Bone)
                                                  : Kids[i] ? "Rig" : m_Descriptor.m_UnknownBones == xskeleton_desc::unknown_bones::AS_BONE ? "Bone" : "Unknown");

                // DropRig: every bone that is Rig (the user's Kind, else the automatic one); never the root, a socket or a bone with an intent
                m_DropRig.clear();
                if (m_Descriptor.m_bDropUnusedRig)
                {
                    std::unordered_map<std::string, const xskeleton_desc::bone*> Ov; xskeleton_desc::merge::CollectOverrides(m_Descriptor.m_RootBone, Ov);
                    std::vector<std::uint8_t> IsBone(n, 0), IsRig(n, 0), Keep(n, 0);
                    for (int i = 0; i < n; ++i)
                    {
                        const auto It = Ov.find(m_Skeleton.m_Bone[i].m_Name); const auto* pOv = It == Ov.end() ? nullptr : It->second;
                        const auto K = pOv ? pOv->m_Kind : xskeleton_desc::bone_kind::AUTO;
                        const std::string& A = m_Details.m_AutoKinds[std::size_t(i)];
                        IsBone[i] = K == xskeleton_desc::bone_kind::REGULAR || K == xskeleton_desc::bone_kind::VIRTUAL || (K == xskeleton_desc::bone_kind::AUTO && m_Descriptor.m_bAutoKinds && A == "Bone");
                        IsRig[i]  = K == xskeleton_desc::bone_kind::RIG || (K == xskeleton_desc::bone_kind::AUTO && m_Descriptor.m_bAutoKinds && A == "Rig");
                        Keep[i]   = m_Skeleton.m_Bone[i].m_iParent < 0 || (pOv && (pOv->m_bExpose || pOv->m_bKeepBone)) || xskeleton_desc::ResolveIntent(pOv ? pOv->m_Intent : xskeleton_desc::bone_intent::AUTO, m_Skeleton.m_Bone[i].m_Name) != xskeleton::intent::NONE;      // (a motion bone stays: folded into its children, root motion would be spread over them)
                    }
                    // every Rig bone goes (Tomas 2026-11-27: the animation follows the skeleton; a rig at runtime is a waste and carries no animation):
                    // its children re-parent onto the nearest kept ancestor. The root stays (a skeleton has exactly one), and sockets/intents.
                    {   // one root: the chain from the root down to the lowest bone every kept bone hangs under stays (Dead Man: rig, c_pos, c_traj -
                        // without it the body bones were left with many roots; it is also where ARP's root motion lives)
                        std::vector<int> Common;
                        bool bFirst = true;
                        for (int i = 0; i < n; ++i)
                        {
                            if ((IsRig[i] && !Keep[i]) || m_Skeleton.m_Bone[i].m_iParent < 0) continue;      // (the root's own one-bone path would cut the chain to it)
                            std::vector<int> Path; for (int b = i; b >= 0 && b < n; b = m_Skeleton.m_Bone[b].m_iParent) Path.insert(Path.begin(), b);
                            if (bFirst) { Common = Path; bFirst = false; continue; }
                            std::size_t k = 0; while (k < Common.size() && k < Path.size() && Common[k] == Path[k]) ++k;
                            Common.resize(k);
                        }
                        // the chain starts at its motion bone when it has one (a bone with the Motion intent: `Root`, `c_traj`...): the unmoving nodes above it
                        // (a DCC's armature object, scene scaffolding) fold away - else the compiled skeleton's top bone is a node that never moves and root
                        // motion (taken from the top bone) reads 0 (the UnrealNamingFixture and the xLION Humanoid, exported from Blender, 2026-11-28)
                        std::size_t First = 0;
                        {
                            std::unordered_map<std::string, const xskeleton_desc::bone*> Ov2; xskeleton_desc::merge::CollectOverrides(m_Descriptor.m_RootBone, Ov2);
                            for (std::size_t k = 0; k < Common.size(); ++k)
                            {
                                const auto& Nm = m_Skeleton.m_Bone[Common[k]].m_Name;
                                const auto It = Ov2.find(Nm); const auto* pO = It == Ov2.end() ? nullptr : It->second;
                                if (xskeleton_desc::ResolveIntent(pO ? pO->m_Intent : xskeleton_desc::bone_intent::AUTO, Nm) == xskeleton::intent::MOTION) { First = k; break; }
                            }
                        }
                        for (std::size_t k = First; k < Common.size(); ++k) Keep[Common[k]] = 1;
                        for (std::size_t k = 0; k < First; ++k)      // (the source root too: the motion bone becomes the top bone - the user's Keep still wins)
                        {
                            std::unordered_map<std::string, const xskeleton_desc::bone*> Ov3; xskeleton_desc::merge::CollectOverrides(m_Descriptor.m_RootBone, Ov3);
                            const auto Io = Ov3.find(m_Skeleton.m_Bone[Common[k]].m_Name);
                            if (Io != Ov3.end() && Io->second && (Io->second->m_bKeepBone || Io->second->m_bExpose)) continue;
                            Keep[Common[k]] = 0; IsRig[Common[k]] = 1;
                        }
                        if (First) LogMessage(xresource_pipeline::msg_type::INFO, std::format("DropUnusedRig: the root chain starts at its motion bone {} ({} unmoving node(s) above it fold away)", m_Skeleton.m_Bone[Common[First]].m_Name, First));
                    }
                    std::vector<std::uint8_t> Drop(n, 0);
                    for (int i = 0; i < n; ++i) Drop[i] = IsRig[i] && !Keep[i];
                    for (int i = 0; i < n; ++i) if (Drop[i]) { m_DropRig.insert(m_Skeleton.m_Bone[i].m_Name); DroppedBy[m_Skeleton.m_Bone[i].m_Name] = "DropUnusedRig"; }
                    LogMessage(xresource_pipeline::msg_type::INFO, std::format("DropUnusedRig: {} rig bones left out of the runtime skeleton", m_DropRig.size()));
                }
                if (m_Descriptor.m_UnknownBones == xskeleton_desc::unknown_bones::DELETE)      // (Auto's leftovers deleted: not a socket, no user Kind)
                {
                    std::unordered_map<std::string, const xskeleton_desc::bone*> Ov; xskeleton_desc::merge::CollectOverrides(m_Descriptor.m_RootBone, Ov);
                    int nDel = 0;
                    for (int i = 0; i < n; ++i)
                    {
                        if (m_Details.m_AutoKinds[std::size_t(i)] != "Unknown" || m_Skeleton.m_Bone[i].m_iParent < 0) continue;
                        const auto It = Ov.find(m_Skeleton.m_Bone[i].m_Name); const auto* pOv = It == Ov.end() ? nullptr : It->second;
                        if (pOv && (pOv->m_bExpose || pOv->m_bKeepBone || pOv->m_Kind != xskeleton_desc::bone_kind::AUTO)) continue;     // (the user's Keep wins)
                        if (m_DropRig.insert(m_Skeleton.m_Bone[i].m_Name).second) { ++nDel; DroppedBy[m_Skeleton.m_Bone[i].m_Name] = "UnknownBones"; }
                    }
                    LogMessage(xresource_pipeline::msg_type::INFO, std::format("UnknownBones Delete: {} bones of unknown kind left out", nDel));
                }
            }
            m_Details.m_DroppedBy.assign(m_Details.m_BoneList.size(), std::string());      // (who left each bone out: the editor shows it, it never guesses the rule)
            for (std::size_t k = 0; k < m_Details.m_BoneList.size(); ++k) if (const auto It = DroppedBy.find(m_Details.m_BoneList[k]); It != DroppedBy.end()) m_Details.m_DroppedBy[k] = It->second;

            std::function<void(xskeleton_desc::details::bone&, int)> Build = [&](xskeleton_desc::details::bone& Dst, int iSrc)
            {
                Dst.m_Name = m_Skeleton.m_Bone[iSrc].m_Name;
                for (int i = 0; i < static_cast<int>(m_Skeleton.m_Bone.size()); ++i)
                    if (m_Skeleton.m_Bone[i].m_iParent == iSrc)
                        Build(Dst.m_Children.emplace_back(), i);
            };

            for (int i = 0; i < static_cast<int>(m_Skeleton.m_Bone.size()); ++i)
            {
                if (m_Skeleton.m_Bone[i].m_iParent == -1)
                {
                    Build(m_Details.m_RootBone, i);
                    break;
                }
            }
        }

        //--------------------------------------------------------------------------------------

        xerr onCompile(void) noexcept override
        {
            //
            // Read the descriptor file...
            //
            displayProgressBar("Loading Descriptor", 0);
            {
                xproperty::settings::context    Context{};
                auto                             DescriptorFileName = std::format(L"{}/{}/Descriptor.txt", m_ProjectPaths.m_Project, m_InputSrcDescriptorPath);

                if (auto Err = m_Descriptor.Serialize(true, DescriptorFileName, Context); Err)
                    return Err;
            }

            //
            // Do a quick validation of the descriptor
            //
            {
                std::vector<std::string> Errors;
                m_Descriptor.Validate(Errors);
                if (not Errors.empty())
                {
                    for (auto& E : Errors)
                        LogMessage(xresource_pipeline::msg_type::ERROR, std::move(E));

                    return xerr::create_f<state, "Validation Errors">();
                }
            }
            displayProgressBar("Loading Descriptor", 1);

            //
            // Load the source data
            //
            displayProgressBar("Importing Skeleton", 0);

            // The source file is a dependency of this resource, registered BEFORE loading it (a broken link still shows as a dependent of the file): it is what the Assets tab counts
            // (the #N of the file) and lists (Find Resource / Open Resource), and what makes a change of the file compile this resource again.
            m_Dependencies.m_Assets.push_back(m_Descriptor.m_ImportAsset);

            if (auto Err = LoadRaw(std::format(L"{}/{}", m_ProjectPaths.m_Project, m_Descriptor.m_ImportAsset)); Err)
                return Err;
            displayProgressBar("Importing Skeleton", 1);

            //
            // Fill the detail structure (raw import, pre-curation - for editor display only)
            //
            ComputeDetailStructure();

            //
            // The runtime skeleton keeps only the joints; the other source nodes (assimp's pivot helpers, the groups above the
            // skeleton) are folded into them - their transforms baked in - and stay in the Details for the editor
            // (documentation/Editors/skeleton_runtime_folding_plan.md)
            //
            {
                auto       Joints  = m_Skeleton.RuntimeJoints();
                xskeleton_desc::merge::KeepIntentBones(m_Descriptor, m_Skeleton, Joints.m_Keep);
                const auto nBefore = m_Skeleton.m_Bone.size();
                for (auto& Name : m_Skeleton.FoldBones(Joints.m_Keep, Joints.m_bSyntheticRoot))
                    LogMessage(xresource_pipeline::msg_type::WARNING, std::format("Node '{}' kept: folding it would not fit translation/rotation/scale", Name));
                LogMessage(xresource_pipeline::msg_type::INFO, std::format("Runtime joints: {} of {} source nodes{}", m_Skeleton.m_Bone.size() - (Joints.m_bSyntheticRoot ? 1 : 0), nBefore, Joints.m_bSyntheticRoot ? std::format(", under a synthetic root '{}'", xraw3d::anim::synthetic_root_name_v) : ""));
            }

            //
            // OK, time to compile
            //
            try
            {
                ApplyPreTransform();

                m_FinalSkeleton.Initialize();

                displayProgressBar("Building Skeleton", 0);
                if (auto Err = BuildFinalSkeleton(); Err)
                    return Err;
                displayProgressBar("Building Skeleton", 1);

                // The bones with an intent, per intent (the user's marks and the suggestions from the names)
                for (int k = 1; k < static_cast<int>(xskeleton::intent::COUNT); ++k)
                {
                    std::string Names;
                    for (int i = 0; i < m_FinalSkeleton.m_nBones; ++i)
                        if (m_FinalSkeleton.m_pBones[i].m_Flags.m_Intent == k) Names += (Names.empty() ? "" : ", ") + m_BoneManifest.m_Bones[i].m_Name;
                    if (!Names.empty()) LogMessage(xresource_pipeline::msg_type::INFO, std::format("Intent {}: {}", xskeleton::intent_names_v[k], Names));
                }

                // Where the joints are in the bind pose (its PreTransform applied): the space the skins bound to this skeleton are in. Only the bones with
                // bind data of their own (an identity inverse bind pose means "none": see ApplyPreTransform)
                {
                    std::vector<xmath::fvec3> Joints;
                    for (int i = 0; i < m_FinalSkeleton.m_nBones; ++i)
                        if (!m_FinalSkeleton.m_pBones[i].m_InvBindPose.isIdentity())
                            Joints.push_back(m_FinalSkeleton.m_pBones[i].m_InvBindPose.Inverse() * xmath::fvec3::fromZero());
                    // How the frozen pose (the rest of the root bone) turns into the bind pose the skin is bound with: where the three axes of the rest go. The identity when the two
                    // agree; when they do not, the Frozen view of a skin shows the mesh turned, and this is the rotation a PostTransform would have to give the frozen pose.
                    if (m_FinalSkeleton.m_nBones > 0 && !m_FinalSkeleton.m_pBones[0].m_InvBindPose.isIdentity())
                    {
                        const xmath::fmat4 Rest  = m_FinalSkeleton.m_pBoneRests[0].m_RestPose.toMatrix();
                        const xmath::fmat4 Bind  = m_FinalSkeleton.m_pBones[0].m_InvBindPose.Inverse();
                        const xmath::fmat4 Turn  = Bind * Rest.Inverse();
                        const auto Dir = [&](const xmath::fvec3& V) { const xmath::fvec3 R = Turn * V - Turn * xmath::fvec3::fromZero(); return R.Length() > 1.0e-12f ? R.NormalizeCopy() : R; };
                        const auto X = Dir({ 1, 0, 0 }), Y = Dir({ 0, 1, 0 }), Z = Dir({ 0, 0, 1 });
                        LogMessage(xresource_pipeline::msg_type::INFO, std::format("Root rest to bind: X goes to {:.3f} {:.3f} {:.3f}, Y to {:.3f} {:.3f} {:.3f}, Z to {:.3f} {:.3f} {:.3f}", X.m_X, X.m_Y, X.m_Z, Y.m_X, Y.m_Y, Y.m_Z, Z.m_X, Z.m_Y, Z.m_Z));
                    }
                    if (!Joints.empty())
                    {
                        const xmath::fbbox Box{ std::span<const xmath::fvec3>(Joints) };
                        const auto         Size = Box.getSize(), Center = Box.getCenter();
                        LogMessage(xresource_pipeline::msg_type::INFO, std::format("Joints {} Size {:.4f} {:.4f} {:.4f} Center {:.4f} {:.4f} {:.4f}", Joints.size(), Size.m_X, Size.m_Y, Size.m_Z, Center.m_X, Center.m_Y, Center.m_Z));
                    }
                }
            }
            catch (std::runtime_error Error)
            {
                LogMessage(xresource_pipeline::msg_type::ERROR, std::format("{}", Error.what()));
                return xerr::create_f<state, "Exception thrown">();
            }

            //
            // Serialize the details structure
            //
            {
                xtextfile::stream File;
                if (auto Err = File.Open(false, std::format(L"{}\\Details.txt", m_ResourceLogPath), xtextfile::file_type::TEXT); Err)
                    return xerr::create_f<state, "Failed while opening the details.txt so it can't be saved">(Err);

                xproperty::settings::context C{};
                // A tree too deep for xproperty's paths is saved apart, in its own table after the properties
                m_Details.m_bCompactTree = xskeleton_desc::details::Depth(m_Details.m_RootBone) > xskeleton_desc::details::compact_depth_v;
                xskeleton_desc::details::bone Tree;
                if (m_Details.m_bCompactTree) std::swap(Tree, m_Details.m_RootBone);
                auto Err = xproperty::sprop::serializer::Stream(File, m_Details, C);
                if (m_Details.m_bCompactTree) std::swap(Tree, m_Details.m_RootBone);
                if (Err) return xerr::create_f<state, "Failed while serializing details.txt">(Err);
                if (m_Details.m_bCompactTree)
                    if (auto Err2 = m_Details.StreamCompactTree(File, m_Details.m_RootBone); Err2)
                        return xerr::create_f<state, "Failed while serializing the bone tree of details.txt">(Err2);
            }

            //
            // Export the bone manifest for downstream plugins (xanim_package.plugin) - named after
            // the consumer, same convention as xmaterial.plugin's own MaterialInstance.txt export.
            //
            {
                xtextfile::stream File;
                if (auto Err = File.Open(false, std::format(L"{}\\AnimPackage.txt", m_ResourceLogPath), xtextfile::file_type::TEXT); Err)
                    return xerr::create_f<state, "Failed while opening AnimPackage.txt so it can't be saved">(Err);

                xproperty::settings::context C{};
                if (auto Err = xproperty::sprop::serializer::Stream(File, m_BoneManifest, C); Err)
                    return xerr::create_f<state, "Failed while serializing AnimPackage.txt">(Err);
            }

            //
            // Export
            //
            int Count = 0;
            for (auto& T : m_Target)
            {
                displayProgressBar("Serializing", Count++ / (float)m_Target.size());

                if (T.m_bValid)
                {
                    Serialize(T.m_DataPath);
                }
            }
            displayProgressBar("Serializing", 1);
            return {};
        }

        //--------------------------------------------------------------------------------------

        void Serialize(const std::wstring_view FilePath)
        {
            xserializer::stream Serializer;
            if (auto Err = Serializer.Save
                ( FilePath
                , m_FinalSkeleton
                , m_OptimizationType == optimization_type::O0 ? xserializer::compression_level::FAST : m_OptimizationType == optimization_type::O1 ? xserializer::compression_level::MEDIUM : xserializer::compression_level::HIGH
                ); Err)
            {
                throw(std::runtime_error(std::string(Err.getMessage())));
            }
        }

        xskeleton_desc::details        m_Details;
        xskeleton_desc::descriptor     m_Descriptor;
        xskeleton_desc::bone_manifest  m_BoneManifest;

        xskeleton::skeleton          m_FinalSkeleton;
        xraw3d::anim                 m_Skeleton;
        std::unordered_set<std::string> m_Weighted;          // R170: the bones the file's meshes are weighted to (by raw name)
        std::unordered_set<std::string> m_Animated;          // R170: the bones the file's clips move (by raw name)
        int                             m_nClips = 0;
        std::unordered_set<std::string> m_DropRig;           // R170: the unused rig bones left out (DropUnusedRig)
    };

    //------------------------------------------------------------------------------------

    std::unique_ptr<instance> instance::Create(void)
    {
        return std::make_unique<implementation>();
    }

    //------------------------------------------------------------------------------------------
    // -SELFTEST: xraw3d's fold on synthetic rigs (documentation/Editors/skeleton_runtime_folding_plan.md)

    int SelfTest()
    {
        int nFailed = 0;
        const auto Check = [&](bool b, const char* pWhat) { if (!b) { ++nFailed; std::printf("SELFTEST FAILED: %s\n", pWhat); } };

        using anim = xraw3d::anim;
        const auto MakeBone = [](const char* pName, int Parent, bool bBound, xmath::fvec3 S, xmath::fquat R, xmath::fvec3 T)
        {
            anim::bone B{};
            B.m_Name = pName; B.m_iParent = Parent; B.m_nChildren = 0; B.m_bHasBind = bBound;
            B.m_BindScale = S; B.m_BindRotation = R; B.m_BindTranslation = T;
            B.m_bScaleKeys = B.m_bRotationKeys = B.m_bTranslationKeys = B.m_bIsMasked = false;
            B.m_BindMatrix = xmath::fmat4::fromIdentity(); B.m_BindMatrixInv = xmath::fmat4::fromIdentity(); B.m_NeutralPose = xmath::fmat4::fromIdentity();
            return B;
        };
        const auto Key = [](xmath::fvec3 S, xmath::fquat R, xmath::fvec3 T) { anim::key_frame K; K.m_Scale = S; K.m_Rotation = R; K.m_Position = T; return K; };
        const auto Global = [](const anim& A, const std::string& Name, int Frame)
        {
            xmath::fmat4 M; A.ComputeRawBoneL2W(A.GetBoneIDFromName(Name), M, Frame); return M.ExtractPosition();
        };
        const auto Near = [](xmath::fvec3 A, xmath::fvec3 B) { return (A - B).Length() < 1.0e-3f; };
        const xmath::fvec3 One(1, 1, 1);
        const xmath::fquat Id = xmath::fquat::fromIdentity();
        const xmath::fquat Q90 = xmath::fquat(xmath::radian3(0_xdeg, 90_xdeg, 0_xdeg));

        // Scene -> Hip (bound) -> helper ($AssimpFbx$, animated) -> Spine (bound) -> Head (unbound end joint)
        {
            anim A; A.m_nFrames = 2; A.m_FPS = 30;
            A.m_Bone = { MakeBone("Scene", -1, false, One, Id, {0, 0, 0})
                       , MakeBone("Hip", 0, true, One, Id, {0, 1, 0})
                       , MakeBone("Hip_$AssimpFbx$_Rotation", 1, false, One, Q90, {0, 0.1f, 0})
                       , MakeBone("Spine", 2, true, One, Id, {0.2f, 0.3f, 0})
                       , MakeBone("Head", 3, false, One, Id, {0, 0.4f, 0}) };
            for (int f = 0; f < 2; ++f)
                for (auto& B : A.m_Bone)
                    A.m_KeyFrame.push_back(Key(B.m_BindScale, (f == 1 && B.m_Name.find("$AssimpFbx$") != std::string::npos) ? xmath::fquat(xmath::radian3(0_xdeg, 45_xdeg, 0_xdeg)) : B.m_BindRotation, B.m_BindTranslation));

            const auto J = A.RuntimeJoints();
            Check(!J.m_Keep[0] && J.m_Keep[1] && !J.m_Keep[2] && J.m_Keep[3] && J.m_Keep[4] && !J.m_bSyntheticRoot, "keep set: the bound chain and its end joint, not the scene node or the helper; Hip is the root");

            const xmath::fvec3 Spine0 = Global(A, "Spine", 0), Spine1 = Global(A, "Spine", 1), Head1 = Global(A, "Head", 1);
            const auto Kept = A.FoldBones(J.m_Keep, J.m_bSyntheticRoot);
            Check(Kept.empty() && A.m_Bone.size() == 3, "the scene node and the helper are folded");
            Check(A.m_Bone[0].m_Name == "Hip" && A.m_Bone[0].m_iParent == -1 && A.m_Bone[1].m_Name == "Spine" && A.m_Bone[1].m_iParent == 0, "Spine hangs from Hip");
            Check(Near(Global(A, "Spine", 0), Spine0) && Near(Global(A, "Spine", 1), Spine1) && Near(Global(A, "Head", 1), Head1), "the helper's animation is baked: every kept joint is where it was, every frame");
        }

        // A group (unbound) holding two bound branches under the scene root -> a synthetic root
        {
            anim A; A.m_nFrames = 1; A.m_FPS = 30;
            A.m_Bone = { MakeBone("RootNode", -1, false, One, Id, {0, 0, 0})
                       , MakeBone("Group", 0, false, One, Q90, {0, 0, 1})
                       , MakeBone("Body", 1, true, One, Id, {0, 1, 0})
                       , MakeBone("Face", 0, true, One, Id, {0, 1.6f, 0}) };
            for (auto& B : A.m_Bone) A.m_KeyFrame.push_back(Key(B.m_BindScale, B.m_BindRotation, B.m_BindTranslation));
            const auto J    = A.RuntimeJoints();
            const auto Body = Global(A, "Body", 0);
            Check(J.m_bSyntheticRoot && !J.m_Keep[0] && !J.m_Keep[1], "two branches under the scene root: a synthetic root, the group folded");
            A.FoldBones(J.m_Keep, J.m_bSyntheticRoot);
            Check(A.m_Bone.size() == 3 && A.m_Bone[0].m_Name == anim::synthetic_root_name_v && A.m_Bone[1].m_iParent == 0 && A.m_Bone[2].m_iParent == 0, "both branches hang from the synthetic root");
            Check(Near(Global(A, "Body", 0), Body), "the group's transform is baked into the branch");
        }

        // A non-uniform scale above a rotated child makes shear: the fold would not fit, the node stays
        {
            anim A; A.m_nFrames = 1; A.m_FPS = 30;
            A.m_Bone = { MakeBone("Hip", -1, true, One, Id, {0, 1, 0})
                       , MakeBone("Squash_$AssimpFbx$_Scaling", 0, false, xmath::fvec3(1, 3, 1), Id, {0, 0, 0})
                       , MakeBone("Arm", 1, true, One, xmath::fquat(xmath::radian3(0_xdeg, 0_xdeg, 45_xdeg)), {0.2f, 0, 0}) };
            for (auto& B : A.m_Bone) A.m_KeyFrame.push_back(Key(B.m_BindScale, B.m_BindRotation, B.m_BindTranslation));
            const auto J    = A.RuntimeJoints();
            const auto Kept = A.FoldBones(J.m_Keep, J.m_bSyntheticRoot);
            Check(Kept.size() == 1 && Kept[0] == "Squash_$AssimpFbx$_Scaling" && A.m_Bone.size() == 3, "a fold that needs shear keeps the node and names it");
        }

        // Intents suggested from the names rigs commonly use
        {
            using xskeleton::intent;
            Check(xskeleton::SuggestIntent("MTP_Global_a")     == intent::FACING,    "MTP_Global_* faces");
            Check(xskeleton::SuggestIntent("JNT_C_B_000_Root") == intent::MOTION,    "a *_Root bone is the motion root");
            Check(xskeleton::SuggestIntent("MTP_Head_b")       == intent::LOOK_AT,   "MTP_Head_* is a look-at");
            Check(xskeleton::SuggestIntent("MTP_L_Foot_a")     == intent::IK_TARGET, "MTP_*_Foot_* is an IK target");
            Check(xskeleton::SuggestIntent("IK_Hand_L")        == intent::IK_TARGET, "IK_* is an IK target");
            Check(xskeleton::SuggestIntent("CC_Base_Spine01")  == intent::NONE,      "an ordinary joint has none");
            Check(xskeleton::SuggestIntent("MTP_Hips_a")       == intent::NONE,      "MTP_Hips_* is not guessed");
        }

        // A descriptor saved before 1.1 (its compact bone table has the per-bone Transform columns, its properties the RootBone Transform) still loads;
        // saved again it has no Transform at all
        {
            const auto Dir = std::filesystem::temp_directory_path() / L"xskeleton_selftest";
            std::error_code Ec;
            std::filesystem::create_directories(Dir, Ec);
            const auto Old = Dir / L"old.txt", New = Dir / L"new.txt";
            {
                std::ofstream(Old, std::ios::binary) << R"(
[ DescriptorVersion ]
{ Major:d  Minor:d }
//-------  -------
     1        0

// New Types
< s32:d u32:g s16:C u16:H s8:c u8:h f32:f f64:F string:s wstring:S u64:G s64:D bool:c full_guid:GG enum:s >

[ xProperties : 3 ]
{ Name:s                                         Value:?                                    }
//---------------------------------------------  ------------------------------------------
  "Skeleton/RootBone/Transform/Scale/X"          ;f32     #3F800000
  "Skeleton/RootBone/Transform/EditorLockScale"  ;bool    0
  "Skeleton/CompactTree"                         ;bool    1

[ BoneOverrides : 2 ]
{ Parent:d  Name:s    Rename:s  Type:d  Expose:d  Delete:d  LOD:d  Scale:fff                      Rotation:fff  Position:fff  Lock:d }
//--------  --------  --------  ------  --------  --------  -----  -----------------------------  ------------  ------------  ------
     -1     "Root"      ""       0        0         0        0    #3F800000 #3F800000 #3F800000    #0 #0 #0      #0 #0 #0      1
      0     "Child"     "Kid"    1        1         0        2    #3F800000 #3F800000 #3F800000    #0 #0 #0      #0 #0 #0      0
)";
            }
            xskeleton_desc::descriptor D;
            xproperty::settings::context C;
            Check(!D.Serialize(true, Old.wstring(), C), "a descriptor saved before 1.1 loads");
            Check(D.m_RootBone.m_Name == "Root" && D.m_RootBone.m_Bones.size() == 1, "the old bone table keeps its tree");
            if (!D.m_RootBone.m_Bones.empty())
            {
                const auto& Child = D.m_RootBone.m_Bones[0];
                Check(Child.m_Name == "Child" && Child.m_Rename == "Kid" && Child.m_Type == xskeleton_desc::bone_type::VIRTUAL && Child.m_bExpose && Child.m_LODLevel == 2, "the old bone table keeps the fields that stay");
            }

            Check(!D.Serialize(false, New.wstring(), C), "a descriptor saves");
            std::ifstream In(New, std::ios::binary);
            const std::string Text((std::istreambuf_iterator<char>(In)), std::istreambuf_iterator<char>());
            Check(Text.find("Rotation:fff") == std::string::npos && Text.find("RootBone/Transform") == std::string::npos, "a saved descriptor has no bone Transform");
            xskeleton_desc::descriptor E;
            Check(!E.Serialize(true, New.wstring(), C) && E.m_RootBone.m_Bones.size() == 1 && E.m_RootBone.m_Bones[0].m_Rename == "Kid", "a saved descriptor loads again");
            std::filesystem::remove_all(Dir, Ec);
        }

        // Joint limits (J1): an old descriptor loads with limits off; the fields round-trip; resolution: preset, override, a name no bone has
        // (warning), a malformed override (error), deterministic; the runtime array round-trips through the serializer
        {
            const auto Dir = std::filesystem::temp_directory_path() / L"xskeleton_selftest_joints";
            std::error_code Ec;
            std::filesystem::create_directories(Dir, Ec);
            xproperty::settings::context C;
            {
                xskeleton_desc::descriptor D;
                Check(D.m_JointLimits == xskeleton_desc::joint_limits_mode::OFF && D.m_JointProfile == xskeleton_desc::joint_profile::HUMANOID_V2, "[JL-002] limits are off by default (an old descriptor stays as it was)");
                D.m_JointLimits = xskeleton_desc::joint_limits_mode::ON;
                auto& O = D.m_JointOverrides.emplace_back();
                O.m_BoneName = "mixamorig:LeftLeg"; O.m_Geometry = xskeleton_desc::joint_geometry::HINGE; O.m_HingeMin = -2; O.m_HingeMax = 120; O.m_Review = xskeleton_desc::joint_review::REVIEWED; O.m_Provenance = "selftest";
                O.m_SwingRadius = { 12.5f, 33.0f }; O.m_SwingZ = xskeleton_desc::joint_axis::LOCKED;
                Check(!D.Serialize(false, (Dir / L"j.txt").wstring(), C), "a descriptor with joint limits saves");
                xskeleton_desc::descriptor E;
                Check(!E.Serialize(true, (Dir / L"j.txt").wstring(), C), "and loads");
                Check(E.m_JointLimits == xskeleton_desc::joint_limits_mode::ON && E.m_JointOverrides.size() == 1, "the mode and the override come back");
                if (E.m_JointOverrides.size() == 1)
                {
                    const auto& P = E.m_JointOverrides[0];
                    Check(P.m_BoneName == O.m_BoneName && P.m_Geometry == O.m_Geometry && P.m_HingeMin == O.m_HingeMin && P.m_HingeMax == O.m_HingeMax && P.m_Review == O.m_Review
                          && P.m_SwingRadius.m_X == 12.5f && P.m_SwingRadius.m_Y == 33.0f && P.m_SwingZ == xskeleton_desc::joint_axis::LOCKED && P.m_Provenance == "selftest", "every override field comes back");
                }
            }
            // a small Mixamo-named rig, T-pose, facing +Z
            std::vector<std::string> Names; std::vector<std::int32_t> Parents; xanimation::pose Rest;
            auto Add = [&](const char* N, int P, xmath::fvec3 T) { Names.push_back(N); Parents.push_back(P); Rest.m_Position.push_back(T); Rest.m_Rotation.push_back(xmath::fquat::fromIdentity()); Rest.m_Scale.push_back(xmath::fvec3(1, 1, 1)); return int(Names.size()) - 1; };
            const int Hips = Add("mixamorig:Hips", -1, { 0, 1, 0 });
            const int Spine = Add("mixamorig:Spine", Hips, { 0, 0.2f, 0 }); const int Neck = Add("mixamorig:Neck", Spine, { 0, 0.4f, 0 }); Add("mixamorig:Head", Neck, { 0, 0.1f, 0 });
            const int Up = Add("mixamorig:LeftUpLeg", Hips, { 0.1f, -0.05f, 0 }); const int Leg = Add("mixamorig:LeftLeg", Up, { 0, -0.45f, 0 });
            const int Foot = Add("mixamorig:LeftFoot", Leg, { 0, -0.45f, 0 }); Add("mixamorig:LeftToeBase", Foot, { 0, -0.05f, 0.12f });
            Add("Helper_Prop", Hips, { 0, 0, 0.3f });
            xskeleton_desc::descriptor D; D.m_JointLimits = xskeleton_desc::joint_limits_mode::ON;
            auto R = xskeleton_joints::Resolve(D, Names, Parents, Rest);
            Check(R.m_Limits[Leg].m_Type == xanimation::joint_type::BALL && R.m_Limits[Leg].m_SwingRy < 0.2f && R.m_Limits[Leg].m_TwistHalf < 0.25f && R.m_Source[Leg].starts_with("preset"), "a new skeleton (Humanoid v2): the knee is a ball that bends like a hinge and twists a little");
            { D.m_JointProfile = xskeleton_desc::joint_profile::HUMANOID_V1;
              Check(xskeleton_joints::Resolve(D, Names, Parents, Rest).m_Limits[Leg].m_Type == xanimation::joint_type::HINGE, "a skeleton with limits on, pinned to Humanoid v1, keeps its hinge knee");
              D.m_JointLimits = xskeleton_desc::joint_limits_mode::OFF;
              Check(xskeleton_joints::Resolve(D, Names, Parents, Rest).m_Limits[Leg].m_Type == xanimation::joint_type::BALL, "limits off: the preview follows the newest preset whatever JointProfile says");
              D.m_JointLimits = xskeleton_desc::joint_limits_mode::ON;
              D.m_JointProfile = xskeleton_desc::joint_profile::HUMANOID_V2; }
            Check(R.m_Limits[Hips].m_Type == xanimation::joint_type::FREE && R.m_Limits[8].m_Type == xanimation::joint_type::FREE && R.m_Source[8] == "unspecified", "[JL-012] hips free; an unknown bone unspecified");
            auto& O = D.m_JointOverrides.emplace_back(); O.m_BoneName = "mixamorig:LeftLeg"; O.m_Geometry = xskeleton_desc::joint_geometry::HINGE; O.m_HingeMin = 0; O.m_HingeMax = 100;
            auto& Bad = D.m_JointOverrides.emplace_back(); Bad.m_BoneName = "NoSuchBone";
            R = xskeleton_joints::Resolve(D, Names, Parents, Rest);
            Check(R.m_Source[Leg].starts_with("override") && std::abs(R.m_Limits[Leg].m_HingeMax - 100.0f * 3.14159265f / 180.0f) < 1e-5f, "an override replaces the preset");
            Check(R.m_Warnings.size() == 1 && R.m_Errors.empty(), "an override naming no bone is a warning, not attached elsewhere");
            const auto R2 = xskeleton_joints::Resolve(D, Names, Parents, Rest);
            bool Same = true; for (std::size_t i = 0; i < Names.size(); ++i) Same = Same && R.m_Limits[i].m_Type == R2.m_Limits[i].m_Type && R.m_Limits[i].m_HingeMax == R2.m_Limits[i].m_HingeMax && R.m_Limits[i].m_SwingRy == R2.m_Limits[i].m_SwingRy && R.m_Limits[i].m_Frame.m_W == R2.m_Limits[i].m_Frame.m_W;
            Check(Same, "[JL-061] resolution is deterministic (descriptor + skeleton only)");
            D.m_JointOverrides.back().m_BoneName = "mixamorig:LeftUpLeg"; D.m_JointOverrides.back().m_Geometry = xskeleton_desc::joint_geometry::HINGE; D.m_JointOverrides.back().m_HingeMin = 10; D.m_JointOverrides.back().m_HingeMax = -10;
            R = xskeleton_joints::Resolve(D, Names, Parents, Rest);
            Check(R.m_Errors.size() == 1 && R.m_Errors[0].find("min above max") != std::string::npos, "[JL-023] a malformed override is an error naming the field");

            // the runtime joint array round-trips through the serializer (and a skeleton without one loads with none)
            for (const bool bWith : { true, false })
            {
                xskeleton::skeleton S; S.Initialize();
                S.m_nBones = 2; S.m_pBones = new xskeleton::skeleton::bone[2]; S.m_pBoneNames = new xskeleton::skeleton::name[2]; S.m_pBoneRests = new xskeleton::skeleton::rest[2];
                S.m_pBones[1].m_iParent = 0; S.m_nLODs = 1; S.m_pLODBoneCount = new std::uint16_t[1]{ 2 };
                if (bWith) { S.m_nJoints = 2; S.m_pJoints = new xskeleton::skeleton::joint[2]; S.m_pJoints[1] = xskeleton_joints::ToRuntime(R2.m_Limits[Leg]); S.m_nMirror = 2; S.m_pMirror = new std::int16_t[2]{ 0, 1 }; S.m_MirrorNormal[0] = 0.6f; S.m_MirrorNormal[2] = -0.8f; S.m_nRoles = 2; S.m_pRoles = new std::uint8_t[2]{ 2, 10 }; }
                const auto File = (Dir / (bWith ? L"with.bin" : L"without.bin")).wstring();
                xserializer::stream W;
                const bool Saved = !W.Save(File, S, xserializer::compression_level::FAST);
                S.Kill();
                xserializer::stream Rd; xskeleton::skeleton* pS = nullptr;
                const bool Loaded = Saved && !Rd.Load(File, pS) && pS;
                Check(Loaded, bWith ? "a skeleton with joints saves and loads" : "a skeleton without joints saves and loads");
                if (Loaded)
                {
                    if (bWith) Check(pS->m_nJoints == 2 && pS->m_pJoints[1].m_Type == 2 && pS->m_pJoints[1].m_HingeMax == xskeleton_joints::ToRuntime(R2.m_Limits[Leg]).m_HingeMax && pS->m_pJoints[1].m_Frame[3] == xskeleton_joints::ToRuntime(R2.m_Limits[Leg]).m_Frame[3], "the joint array comes back field for field");
                    if (bWith) Check(pS->m_nMirror == 2 && pS->m_pMirror[1] == 1 && pS->m_MirrorNormal[0] == 0.6f && pS->m_MirrorNormal[2] == -0.8f, "the mirror table comes back");
                    if (bWith) Check(pS->getRoles().size() == 2 && pS->m_pRoles[0] == 2 && pS->m_pRoles[1] == 10, "the body roles come back");
                    else Check(pS->m_nJoints == 0 && pS->getJoints().empty(), "[JL-001] no array: every joint free");
                    if (!bWith) Check(pS->getMirror().empty() && pS->getRoles().empty(), "no mirror table, no roles: none comes back");
                    xserializer::default_memory_handler_v.Free(xserializer::mem_type{ .m_bUnique = true }, pS);     // one block: the arrays live inside it
                }
            }
            std::filesystem::remove_all(Dir, Ec);
        }

        std::printf(nFailed ? "SELFTEST: %d failed\n" : "SELFTEST: OK\n", nFailed);
        return nFailed;
    }
}
