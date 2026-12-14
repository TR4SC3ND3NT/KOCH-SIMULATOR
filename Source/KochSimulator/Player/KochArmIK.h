// Two-bone arm IK shared by the first-person anim instances (UKochPlayerAnimInstance, UKochItemArmsAnimInstance).

#pragma once

#include "CoreMinimal.h"
#include "BonePose.h"

namespace KochArmIK
{
	/** Two-bone IK of one arm to Target (hand location and rotation), the elbow toward JointTarget. The forearm then
	 *  rolls by TwistShare of what keeps the hand-to-forearm twist as in the clip (the twist bones tear otherwise). */
	void SolveArm(FCSPose<FCompactPose>& Pose, FCompactPoseBoneIndex Upper, FCompactPoseBoneIndex Lower, FCompactPoseBoneIndex Hand,
		const FTransform& Target, const FVector& JointTarget, float TwistShare, TArray<FBoneTransform, TInlineAllocator<6>>& Out);

	/** Compact pose index of a bone by name (INDEX_NONE when the LOD or skeleton lacks it). */
	FCompactPoseBoneIndex Bone(const FBoneContainer& Bones, FName Name);
}
