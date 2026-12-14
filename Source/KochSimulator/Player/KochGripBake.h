// Grip bake (true first person): fits the hero's hands to the held gun's real geometry once, when the gun is ready in
// hand. The palm is pushed out of the surface, then every finger and the thumb curl joint by joint until they touch the
// gun's triangles; the result (finger joints relative to the hand, palm offset) is replayed each frame by
// UKochPlayerAnimInstance after the arm IK. Works for any gun with a visible static-mesh model. Used by
// UKochTrueFirstPersonComponent; the self-test (koch.PoseTest) counts what still crosses the gun. Owner: R3.

#pragma once

#include "CoreMinimal.h"

class USceneComponent;
class USkeletalMeshComponent;

namespace KochGrip
{
	/** A gun's visible models as triangles in the gun mesh's component space (cm), with per-triangle boxes. */
	struct FTriangles
	{
		TArray<FVector> Corners; // three per triangle
		TArray<FBox> Boxes;
		bool IsEmpty() const { return Boxes.IsEmpty(); }
	};

	/** One hand fitted to a gun: the fitted finger joints relative to the hand bone, and how far the hand had to move
	 *  (gun space, cm) so the palm stays out of the gun. */
	struct FBakedHand
	{
		TArray<FName> Bones;
		TArray<FTransform> RelativeToHand;
		FVector PalmOffset = FVector::ZeroVector;
		bool bValid = false;
		/** Per digit, for the log: joint angles found (degrees) or why a joint was left ("in" = stuck inside, "-" = no reach). */
		FString Report;
	};

	/** Visible static-mesh models attached to Gun (LOD0 render data read on the CPU). */
	void GatherTriangles(const USceneComponent* Gun, FTriangles& Out);

	/** Does segment A-B (gun space) cross any triangle? */
	bool SegmentHits(const FTriangles& Triangles, const FVector& A, const FVector& B);

	/** Is P (gun space) inside the gun? Ray parity along three axes, two of three must agree (models are rarely watertight). */
	bool IsInside(const FTriangles& Triangles, const FVector& P);

	/** Fits hand Side ("l" or "r") of Body, posed on the gun (GunWorld; GunForward = its bore in gun space), to the
	 *  triangles. False: bones missing. */
	bool BakeHand(const USkeletalMeshComponent& Body, const FTransform& GunWorld, const FVector& GunForward, const FTriangles& Triangles, const TCHAR* Side, FBakedHand& Out);
}
