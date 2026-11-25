#include "knightAnimGraphNode_HandGripFix.h"

#define LOCTEXT_NAMESPACE "knightAnimGraphNode_HandGripFix"

FText UAnimGraphNode_knightHandGripFix::GetControllerDescription() const
{
	return LOCTEXT("ControllerDescription", "Knight Hand Grip Fix");
}

FText UAnimGraphNode_knightHandGripFix::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return GetControllerDescription();
}

FText UAnimGraphNode_knightHandGripFix::GetTooltipText() const
{
	return LOCTEXT("Tooltip", "Undoes the constant hand rotation offset from the mannequin-to-knight retarget, so the wrists are straight, and moves the weapon bone so the hilt stays in the palm (weapon direction unchanged). Place one right after the pose output, before Mass Lag and the left hand IK, and a second one with After Hand IK on right before Component To Local for the left wrist and the two-handed grip.");
}

#undef LOCTEXT_NAMESPACE
