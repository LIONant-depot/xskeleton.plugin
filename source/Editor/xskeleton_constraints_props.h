#ifndef XSKELETON_CONSTRAINTS_PROPS_H
#define XSKELETON_CONSTRAINTS_PROPS_H
#pragma once
// The Constraints panel as properties (Tomas 2026-11-28: "most of those things should be properties in a property panel, not hard coded
// widgets... we only go outside the property panel when it is necessary"). Plain data: the session fills it each frame (Sync), the shared
// inspector draws it in the editor's theme, then the session turns what changed and the buttons pressed into its commands (Apply) - the
// same JointSet / JointsView commands as the console, so undo and console parity do not change. A button is a string member: reading
// gives its label, writing (a click) raises its flag.

namespace xskeleton_editor
{
    enum class cp_shape : std::uint8_t { NONE, FIXED, HINGE, BALL };
    static constexpr auto cp_shape_v = std::array
    { xproperty::settings::enum_item("None (moves freely)", cp_shape::NONE)
    , xproperty::settings::enum_item("Fixed",               cp_shape::FIXED)
    , xproperty::settings::enum_item("Hinge",               cp_shape::HINGE)
    , xproperty::settings::enum_item("Ball",                cp_shape::BALL)
    };
    enum class cp_axis : std::uint8_t { FREE, LIMITED, LOCKED };
    static constexpr auto cp_axis_v = std::array
    { xproperty::settings::enum_item("Free",    cp_axis::FREE)
    , xproperty::settings::enum_item("Limited", cp_axis::LIMITED)
    , xproperty::settings::enum_item("Locked",  cp_axis::LOCKED)
    };
    enum class cp_drag : std::uint8_t { FREE, X, Y, Z };
    static constexpr auto cp_drag_v = std::array
    { xproperty::settings::enum_item("Free (camera plane)", cp_drag::FREE)
    , xproperty::settings::enum_item("X",                   cp_drag::X)
    , xproperty::settings::enum_item("Y",                   cp_drag::Y)
    , xproperty::settings::enum_item("Z",                   cp_drag::Z)
    };
    enum class cp_pin : std::uint8_t { POSITION = 1, ROTATION = 2, BOTH = 3 };
    static constexpr auto cp_pin_v = std::array
    { xproperty::settings::enum_item("Position", cp_pin::POSITION)
    , xproperty::settings::enum_item("Rotation", cp_pin::ROTATION)
    , xproperty::settings::enum_item("Both",     cp_pin::BOTH)
    };
    enum class cp_profile : std::uint8_t { NONE, V1, V2, V3, V4 };
    static constexpr auto cp_profile_v = std::array
    { xproperty::settings::enum_item("None",        cp_profile::NONE)
    , xproperty::settings::enum_item("Humanoid v1", cp_profile::V1)
    , xproperty::settings::enum_item("Humanoid v2", cp_profile::V2)
    , xproperty::settings::enum_item("Humanoid v3", cp_profile::V3)
    , xproperty::settings::enum_item("Humanoid v4", cp_profile::V4)
    };
    enum class cp_show : std::uint8_t { SELECTED, CHAIN, ATTENTION, ALL };
    static constexpr auto cp_show_v = std::array
    { xproperty::settings::enum_item("Selected",        cp_show::SELECTED)
    , xproperty::settings::enum_item("Chain",           cp_show::CHAIN)
    , xproperty::settings::enum_item("Needs attention", cp_show::ATTENTION)
    , xproperty::settings::enum_item("All",             cp_show::ALL)
    };

// a button member: Label shown, a click raises Flag
#define XSK_CP_BUTTON(NAME, TYPE, LABEL, FLAG, HELP) \
    obj_member< NAME, +[](TYPE& O, bool bRead, std::string& V) { if (bRead) V = LABEL; else O.FLAG = true; }, member_ui<std::string>::button<>, member_help<HELP> >
// a button shown only while SHOWN (an expression of O) holds
#define XSK_CP_BUTTON_IF(NAME, TYPE, LABEL, FLAG, HELP, SHOWN) \
    obj_member< NAME, +[](TYPE& O, bool bRead, std::string& V) { if (bRead) V = LABEL; else O.FLAG = true; }, member_ui<std::string>::button<>, member_help<HELP> \
              , member_dynamic_flags<+[](const TYPE& O) { xproperty::flags::type F{}; F.m_bDontShow = !(SHOWN); return F; }> >

    struct cp_frame
    {
        std::string m_State;            // suggested / confirmed / needs confirmation
        float       m_Roll = 0;
        bool        m_bPending = false;
        bool        m_bConfirm = false, m_bSnapPose = false, m_bSnapClips = false, m_bTurnRange = false, m_bKeepRange = false, m_bCancel = false;

        XPROPERTY_DEF
        ( "Frame", cp_frame
        , obj_member<"State", &cp_frame::m_State, member_flags<flags::SHOW_READONLY>, member_help<"x (red) runs along the bone, z (blue) is the axis a hinge bends about. Confirm it, roll it, or snap it to a bent test pose or to the clips.">>
        , XSK_CP_BUTTON("Confirm", cp_frame, "Confirm the frame", m_bConfirm, "The frame drawn is right: keep it as is.")
        , obj_member<"RollDegrees", &cp_frame::m_Roll, member_help<"Roll the frame about the bone: the new frame is shown as pending (turn the range with it or keep the range).">>
        , XSK_CP_BUTTON("SnapToPose",  cp_frame, "Snap to the test pose's bend", m_bSnapPose, "Bend this joint with a test pull, then snap: the hinge axis (z) becomes the axis the pose bends about.")
        , XSK_CP_BUTTON("BendAxisFromAnimations", cp_frame, "Bend axis from animations", m_bSnapClips, "The joint's bend axis (z) becomes the axis it bends about in the animations of this skeleton.")
        , XSK_CP_BUTTON_IF("TurnRange",   cp_frame, "Turn the range with the new frame", m_bTurnRange, "The pending frame turns the allowed range with it (the orange outline).", O.m_bPending)
        , XSK_CP_BUTTON_IF("KeepRange",   cp_frame, "Keep the range where it is", m_bKeepRange, "The pending frame keeps the allowed range where it is (the dotted cyan outline).", O.m_bPending)
        , XSK_CP_BUTTON_IF("CancelFrame", cp_frame, "Cancel the new frame", m_bCancel, "Forget the pending frame.", O.m_bPending)
        )
    };

    struct cp_selected
    {
        std::string     m_Bone, m_OtherSide, m_Source, m_Review;
        bool            m_bHas = false, m_bSymmetry = true;
        cp_shape        m_Shape = cp_shape::BALL;
        xmath::fvec2    m_Bend{}, m_ConeCentre{}, m_ConeRadius{}, m_Twist{};      // degrees (hinge min/max; cone y, z; twist centre, +-)
        cp_axis         m_AxisY = cp_axis::LIMITED, m_AxisZ = cp_axis::LIMITED, m_AxisTwist = cp_axis::LIMITED;
        std::string     m_Include;      // the Include proposal while it runs
        bool            m_bIncluding = false;
        cp_frame        m_Frame;
        bool            m_bIncludeStart = false, m_bIncludeAccept = false, m_bIncludeBall = false, m_bIncludeCancel = false;
        bool            m_bCheck = false, m_bReviewed = false, m_bReset = false, m_bMirror = false;

        bool IsBall()  const noexcept { return m_bHas && m_Shape == cp_shape::BALL; }
        bool IsHinge() const noexcept { return m_bHas && m_Shape == cp_shape::HINGE; }

        XPROPERTY_DEF
        ( "Selected", cp_selected
        , obj_member<"Bone",       &cp_selected::m_Bone,      member_flags<flags::SHOW_READONLY>, member_help<"The bone whose constraint this is: click a bone in the view to pick another.">>
        , obj_member<"OtherSide",  &cp_selected::m_OtherSide, member_flags<flags::SHOW_READONLY>, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_OtherSide.empty(); return F; }> >
        , obj_member<"Symmetry",   &cp_selected::m_bSymmetry, member_help<"On: every edit here is mirrored onto the other side too.">, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_OtherSide.empty(); return F; }> >
        , obj_member<"Source",     &cp_selected::m_Source,    member_flags<flags::SHOW_READONLY>, member_help<"Where this constraint comes from: an override, the profile's preset, a generic default to review, a driven helper, or nobody decided yet.">>
        , obj_member<"Review",     &cp_selected::m_Review,    member_flags<flags::SHOW_READONLY> >
        , obj_member<"Shape",      &cp_selected::m_Shape,     member_enum_span<cp_shape_v>, member_help<"None: the bone moves freely (a choice). Hinge: bends about one axis. Ball: a cone of swing and a twist range.">, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.m_bHas; return F; }> >
        , obj_member<"BendRange",  &cp_selected::m_Bend,       member_help<"Degrees: the hinge's lowest and highest bend.">, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.IsHinge(); return F; }> >
        , obj_member<"ConeCentre", &cp_selected::m_ConeCentre, member_help<"Degrees (y, z): where the cone of swing points.">, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.IsBall(); return F; }> >
        , obj_member<"ConeRadius", &cp_selected::m_ConeRadius, member_help<"Degrees (y, z): how far the bone may swing from the centre each way.">, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.IsBall(); return F; }> >
        , obj_member<"Twist",      &cp_selected::m_Twist,      member_help<"Degrees (centre, +-): the twist range about the bone.">, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.IsBall(); return F; }> >
        , obj_member<"ConeY",      &cp_selected::m_AxisY,      member_enum_span<cp_axis_v>, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.IsBall(); return F; }> >
        , obj_member<"ConeZ",      &cp_selected::m_AxisZ,      member_enum_span<cp_axis_v>, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.IsBall(); return F; }> >
        , obj_member<"TwistAxis",  &cp_selected::m_AxisTwist,  member_enum_span<cp_axis_v>, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.IsBall(); return F; }> >
        , XSK_CP_BUTTON_IF("IncludeAPose", cp_selected, "Include a pose...", m_bIncludeStart, "Pull the chain (orange handle) into the pose this joint should allow: only this joint's limit is lifted; then Include or Cancel.", O.m_bHas && !O.m_bIncluding)
        , obj_member<"Proposal",   &cp_selected::m_Include,    member_flags<flags::SHOW_READONLY>, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.m_bIncluding; return F; }> >
        , XSK_CP_BUTTON_IF("Include",       cp_selected, "Include it", m_bIncludeAccept, "The limit grows just enough to include the pulled pose (one undo step).", O.m_bIncluding)
        , XSK_CP_BUTTON_IF("MakeItABall",   cp_selected, "Make it a ball", m_bIncludeBall, "A separate, explicit change: the joint becomes a ball fitted to its hinge range and this pose.", O.m_bIncluding && O.IsHinge())
        , XSK_CP_BUTTON_IF("CancelInclude", cp_selected, "Cancel", m_bIncludeCancel, "Nothing changes.", O.m_bIncluding)
        , obj_member<"Frame",      &cp_selected::m_Frame, member_dynamic_flags<+[](const cp_selected& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.m_bHas; return F; }> >
        , XSK_CP_BUTTON_IF("CheckThisJoint", cp_selected, "Check this joint", m_bCheck, "Moves the joint through its whole range (parent held), shows the other side, then asks.", O.m_bHas)
        , XSK_CP_BUTTON_IF("MarkReviewed",   cp_selected, "Mark reviewed", m_bReviewed, "You looked at this joint: its values are recorded as reviewed; a later change asks again.", O.m_bHas)
        , XSK_CP_BUTTON_IF("ResetToAuto",    cp_selected, "Reset to the profile", m_bReset, "The override goes; the profile's preset (or none) applies again.", O.m_bHas)
        , XSK_CP_BUTTON_IF("MirrorToOther",  cp_selected, "Mirror to the other side", m_bMirror, "The other side takes this constraint, mirrored.", O.m_bHas && !O.m_OtherSide.empty())
        )
    };

    struct cp_row       // one line of a list: a label, a detail and up to two buttons
    {
        std::string m_Label, m_Detail, m_BLabel;     // (m_BLabel: the second button's words; empty: Confirm / delete)
        int         m_Bone = -1, m_Index = -1;
        bool        m_bA = false, m_bB = false, m_bHasB = false;
        XPROPERTY_DEF
        ( "Row", cp_row
        , obj_member<"Name",   &cp_row::m_Label,  member_flags<flags::SHOW_READONLY> >
        , obj_member<"Detail", &cp_row::m_Detail, member_flags<flags::SHOW_READONLY> >
        , XSK_CP_BUTTON("Select", cp_row, "Select / show", m_bA, "Select it (a test pose: show it as the held test).")
        , obj_member< "Action", +[](cp_row& O, bool bRead, std::string& V) { if (bRead) V = O.m_bHasB ? (O.m_BLabel.empty() ? std::string("Confirm / delete") : O.m_BLabel) : std::string("-"); else if (O.m_bHasB) O.m_bB = true; }, member_ui<std::string>::button<>
                    , member_help<"Needs attention: confirm the frame drawn. A test pose: delete it (one undo step).">
                    , member_dynamic_flags<+[](const cp_row& O) { xproperty::flags::type F{}; F.m_bDontShow = !O.m_bHasB; return F; }> >
        )
    };

    // The saved tests (Tomas 2026-11-30): Tests[], each a Name, its Poses[] (each with Save pose) and Passed. A test solves its poses in
    // order, each reached point pinned before the next; it stops at the first pose that misses
    struct cp_pose_row
    {
        std::string m_Label, m_Result;
        int         m_Test = -1, m_Index = -1;
        bool        m_bSave = false, m_bDelete = false;
        XPROPERTY_DEF
        ( "Pose", cp_pose_row
        , obj_member<"Pose",   &cp_pose_row::m_Label,  member_flags<flags::SHOW_READONLY>, member_help<"The bone pulled and the point it must reach (model space, metres).">>
        , obj_member<"Result", &cp_pose_row::m_Result, member_flags<flags::SHOW_READONLY>, member_help<"Reached, or how far it missed and why. Poses after a miss are not run.">>
        , XSK_CP_BUTTON("SavePose",   cp_pose_row, "Save pose", m_bSave,   "This pose becomes the pull you are holding now (one undo step).")
        , XSK_CP_BUTTON("DeletePose", cp_pose_row, "Delete pose", m_bDelete, "Removes this pose from the test (one undo step).")
        )
    };
    struct cp_test_row
    {
        std::string                 m_Name, m_Passed;
        int                         m_Index = -1;
        std::vector<cp_pose_row>    m_Poses;
        bool                        m_bShow = false, m_bAdd = false, m_bDelete = false;
        XPROPERTY_DEF
        ( "Test", cp_test_row
        , obj_member<"Name",   &cp_test_row::m_Name,   member_flags<flags::SHOW_READONLY> >
        , obj_member<"Passed", &cp_test_row::m_Passed, member_flags<flags::SHOW_READONLY>, member_help<"Every pose reached, each held while the next was solved. Re-run after every limit change.">>
        , obj_member<"Poses",  &cp_test_row::m_Poses,  member_array_size_readonly<> >
        , XSK_CP_BUTTON("AddPose",    cp_test_row, "Add the held pull as the next pose", m_bAdd, "Pull a bone first: that pull becomes this test's next pose (one undo step).")
        , XSK_CP_BUTTON("Show",       cp_test_row, "Show", m_bShow, "Runs this test in the view: its poses in order, left on the last one solved.")
        , XSK_CP_BUTTON("DeleteTest", cp_test_row, "Delete test", m_bDelete, "Removes the test (one undo step).")
        )
    };
    struct cp_poses
    {
        std::string                 m_Summary;
        std::vector<cp_test_row>    m_Tests;
        bool                        m_bSave = false, m_bRunAll = false, m_bNext = false;
        XPROPERTY_DEF
        ( "Tests", cp_poses
        , obj_member<"Summary", &cp_poses::m_Summary, member_flags<flags::SHOW_READONLY>, member_help<"Saved tests are re-run after every limit change (undo included).">>
        , XSK_CP_BUTTON("NewTest", cp_poses, "New test from the held pull", m_bSave, "A new test: the feet and pins as they are now, the held pull as its first pose.")
        , XSK_CP_BUTTON("RunAll", cp_poses, "Run all", m_bRunAll, "Every test, one after the other, on the current limits and IK: passed or not.")
        , XSK_CP_BUTTON("Next", cp_poses, "Next", m_bNext, "Shows the next test (one per click, round the list) and says whether it passes.")
        , obj_member<"Tests",   &cp_poses::m_Tests, member_array_size_readonly<> >
        )
    };

    struct cp_test
    {
        bool                m_bFeetPlanted = false;
        bool                m_bShowLabels = true;       // the words drawn in the view (handle names, the joint summary, Relaxed / Twist now); hover tips stay
        cp_drag             m_DragAlong = cp_drag::FREE;
        cp_pin              m_PinMode = cp_pin::BOTH;
        std::string         m_Result;
        std::vector<cp_row> m_Pins, m_AtStop;
        bool                m_bPin = false, m_bClearPins = false, m_bReset = false;
        XPROPERTY_DEF
        ( "TestPose", cp_test
        , obj_member<"ShowLabels",  &cp_test::m_bShowLabels, member_help<"Show the words in the view (handle names, the joint summary, Relaxed, Twist now, pin, swivel, pull). Off when they get in the way; pointing at a handle still explains it.">>
        , obj_member<"FeetPlanted", &cp_test::m_bFeetPlanted, member_help<"A pull moves the whole body: both feet stay where they are, the hips move - every joint inside its limit.">>
        , obj_member<"DragAlong",   &cp_test::m_DragAlong,   member_enum_span<cp_drag_v>, member_help<"Free: the orange handle follows the mouse on the plane facing the camera. X, Y, Z: only along that axis.">>
        , obj_member<"PinMode",     &cp_test::m_PinMode,     member_enum_span<cp_pin_v>, member_help<"What a new pin holds: position, rotation or both.">>
        , XSK_CP_BUTTON("PinSelected", cp_test, "Pin / unpin the selected bone", m_bPin, "The selected bone holds where it is now (red pin) while another is pulled; the body moves around it.")
        , XSK_CP_BUTTON("ClearPins",   cp_test, "Clear the pins", m_bClearPins, "Every pin goes.")
        , obj_member<"Pins",        &cp_test::m_Pins, member_array_size_readonly<> >
        , obj_member<"Result",      &cp_test::m_Result, member_flags<flags::SHOW_READONLY>, member_help<"The last pull: reached or how far short and why; the twist; how far the elbow/knee swung; whether the feet and pins held.">>
        , obj_member<"AtAStop",     &cp_test::m_AtStop, member_array_size_readonly<> >
        , XSK_CP_BUTTON("ResetTestPose", cp_test, "Reset the test pose", m_bReset, "The pose goes back to rest (limits are never touched by it).")
        )
    };

    // SetConstraintsFromAnimations: find the packages made for this skeleton, remove the ones you do not want, run
    struct cp_from_anims
    {
        bool                            m_bFind = false, m_bRun = false;
        std::vector<xrsc::anim_package> m_Animations;
        XPROPERTY_DEF
        ( "SetConstraintsFromAnimations", cp_from_anims
        , XSK_CP_BUTTON("FindAnimationPackages", cp_from_anims, "Find animation packages", m_bFind, "Fills the list with every animation package made for this skeleton.")
        , obj_member<"Animations", &cp_from_anims::m_Animations, member_ui_open<true>, member_help<"The animation packages whose motion sets the constraints: remove the ones you do not want.">>
        , XSK_CP_BUTTON("RunAnalysis", cp_from_anims, "SetConstraintsFromAnimations", m_bRun, "Sets every joint's limit to the full range it moves through in these animations (2 degrees margin); joints that never move or that the rig drives keep theirs. One undo step.")
        )
    };

    struct cp_whole
    {
        cp_profile          m_Profile = cp_profile::V4;
        std::string         m_Counts, m_Counts2;
        cp_show             m_Show = cp_show::SELECTED;
        XPROPERTY_DEF
        ( "WholeSkeleton", cp_whole
        , obj_member<"Profile", &cp_whole::m_Profile, member_enum_span<cp_profile_v>, member_help<"The preset the joints without an override take, pinned when limits were turned on (changing it is one undo step).">>
        , obj_member<"Joints",  &cp_whole::m_Counts,  member_flags<flags::SHOW_READONLY> >
        , obj_member<"Others",  &cp_whole::m_Counts2, member_flags<flags::SHOW_READONLY>, member_help<"Generic: a soft default on a bone no preset knows - review it. Driven: a helper the rig moves - no limit needed. No limit: nobody decided yet.">>
        , obj_member<"Show",    &cp_whole::m_Show,    member_enum_span<cp_show_v>, member_help<"Which joints draw their range in the view.">>
        )
    };

    struct constraints_props
    {
        bool                m_bMode = false, m_bLimitsOn = false;
        std::string         m_Message;
        cp_selected         m_Sel;
        cp_test             m_Test;
        cp_poses            m_Saved;      // (the saved tests are the skeleton's data: on the right, the IK tab shows the same list)
        std::vector<cp_row> m_Attention;
        cp_whole            m_Whole;
        cp_from_anims       m_FromAnims;
        XPROPERTY_DEF
        ( "JointLimits", constraints_props
        , obj_member<"LimitsOn",        &constraints_props::m_bLimitsOn, member_help<"Off: what you see is a preview (compiled skeletons have no limits). On: the limits are compiled; the profile is pinned.">>
        , obj_member<"Message",         &constraints_props::m_Message, member_flags<flags::SHOW_READONLY>, member_dynamic_flags<+[](const constraints_props& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Message.empty(); return F; }> >
        , obj_member<"Selected",        &constraints_props::m_Sel >
        , obj_member<"SavedTests",      &constraints_props::m_Saved >
        , obj_member<"NeedsAttention",  &constraints_props::m_Attention, member_array_size_readonly<> >
        , obj_member<"WholeSkeleton",   &constraints_props::m_Whole >
        , obj_member<"SetConstraintsFromAnimations", &constraints_props::m_FromAnims >
        )
    };
#undef XSK_CP_BUTTON
#undef XSK_CP_BUTTON_IF
    XPROPERTY_REG(cp_frame)
    XPROPERTY_REG(cp_selected)
    XPROPERTY_REG(cp_row)
    XPROPERTY_REG(cp_test)
    XPROPERTY_REG(cp_pose_row)
    XPROPERTY_REG(cp_test_row)
    XPROPERTY_REG(cp_poses)
    XPROPERTY_REG(cp_whole)
    XPROPERTY_REG(cp_from_anims)
    XPROPERTY_REG(constraints_props)
}
#endif
