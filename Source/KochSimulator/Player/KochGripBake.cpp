// See KochGripBake.h.

#include "Player/KochGripBake.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"

namespace
{
	constexpr float BakePalmStep = 0.25f;      // cm the palm is moved out of the gun per try
	constexpr int32 BakePalmTries = 24;        // so at most 6 cm
	constexpr double BakeRayLength = 300.0;    // cm, longer than any gun, for the inside test
	constexpr float BakeFingerOpen = -30.0f;   // degrees a finger's knuckle starts open before closing on the gun
	constexpr float BakeFingerClose = 105.0f;  // degrees a finger joint may flex at most
	constexpr float BakeThumbClose = 35.0f;    // degrees a thumb joint may flex at most
	constexpr double BakeThumbLean = 0.65;     // how far the thumb leans from the bore toward the gun beside it
	constexpr double BakeNearRadius = 10.0;    // cm around the thumb's base that count as "the gun beside it"
	constexpr float BakeFingerStep = 2.0f;     // degrees per search step
	constexpr float BakeTipShare = 0.85f;      // no tip bone: the last segment is taken as this share of the middle one

	const TCHAR* const BakeDigits[] = { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };

	FName BakeBone(const TCHAR* Digit, int32 Joint, const TCHAR* Side)
	{
		return FName(*FString::Printf(TEXT("%s_0%d_%s"), Digit, Joint, Side));
	}
}

void KochGrip::GatherTriangles(const USceneComponent* Gun, FTriangles& Out)
{
	Out.Corners.Reset();
	Out.Boxes.Reset();
	if (!Gun)
	{
		return;
	}
	for (const USceneComponent* Child : Gun->GetAttachChildren())
	{
		const UStaticMeshComponent* Model = Cast<UStaticMeshComponent>(Child);
		const UStaticMesh* Mesh = Model && Model->IsVisible() ? Model->GetStaticMesh() : nullptr;
		const FStaticMeshRenderData* Render = Mesh ? Mesh->GetRenderData() : nullptr;
		if (!Render || Render->LODResources.IsEmpty())
		{
			continue;
		}
		const FStaticMeshLODResources& Lod = Render->LODResources[0];
		const FPositionVertexBuffer& Positions = Lod.VertexBuffers.PositionVertexBuffer;
		const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
		if (Positions.GetNumVertices() == 0 || Indices.Num() < 3)
		{
			continue;
		}
		const FTransform ToGun = Model->GetComponentTransform().GetRelativeTransform(Gun->GetComponentTransform());
		Out.Corners.Reserve(Out.Corners.Num() + Indices.Num());
		Out.Boxes.Reserve(Out.Boxes.Num() + Indices.Num() / 3);
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
		{
			const FVector A = ToGun.TransformPosition(FVector(Positions.VertexPosition(Indices[I])));
			const FVector B = ToGun.TransformPosition(FVector(Positions.VertexPosition(Indices[I + 1])));
			const FVector C = ToGun.TransformPosition(FVector(Positions.VertexPosition(Indices[I + 2])));
			Out.Corners.Add(A);
			Out.Corners.Add(B);
			Out.Corners.Add(C);
			Out.Boxes.Add(FBox(A.ComponentMin(B).ComponentMin(C), A.ComponentMax(B).ComponentMax(C)));
		}
	}
}

bool KochGrip::SegmentHits(const FTriangles& Triangles, const FVector& A, const FVector& B)
{
	const FBox Segment(A.ComponentMin(B), A.ComponentMax(B));
	for (int32 T = 0; T < Triangles.Boxes.Num(); ++T)
	{
		if (!Triangles.Boxes[T].Intersect(Segment))
		{
			continue;
		}
		FVector Point;
		FVector Normal;
		if (FMath::SegmentTriangleIntersection(A, B, Triangles.Corners[T * 3], Triangles.Corners[T * 3 + 1], Triangles.Corners[T * 3 + 2], Point, Normal))
		{
			return true;
		}
	}
	return false;
}

bool KochGrip::IsInside(const FTriangles& Triangles, const FVector& P)
{
	int32 Votes = 0;
	for (const FVector& Direction : { FVector::ForwardVector, FVector::RightVector, FVector::UpVector })
	{
		const FVector End = P + Direction * BakeRayLength;
		const FBox Ray(P.ComponentMin(End), P.ComponentMax(End));
		int32 Crossings = 0;
		for (int32 T = 0; T < Triangles.Boxes.Num(); ++T)
		{
			FVector Point;
			FVector Normal;
			if (Triangles.Boxes[T].Intersect(Ray)
				&& FMath::SegmentTriangleIntersection(P, End, Triangles.Corners[T * 3], Triangles.Corners[T * 3 + 1], Triangles.Corners[T * 3 + 2], Point, Normal))
			{
				++Crossings;
			}
		}
		Votes += Crossings & 1;
	}
	return Votes >= 2;
}

bool KochGrip::BakeHand(const USkeletalMeshComponent& Body, const FTransform& GunWorld, const FVector& GunForward, const FTriangles& Triangles, const TCHAR* Side, FBakedHand& Out)
{
	Out = FBakedHand();
	const bool bLeft = FCString::Strcmp(Side, TEXT("l")) == 0;
	const FName HandBone(*FString::Printf(TEXT("hand_%s"), Side));
	if (Triangles.IsEmpty() || Body.GetBoneIndex(HandBone) == INDEX_NONE)
	{
		return false;
	}
	auto InGun = [&](const FName Bone) { return Body.GetSocketTransform(Bone, RTS_World).GetRelativeTransform(GunWorld); };

	// the posed hand and its fingers in gun space (three joints each, plus an estimated tip)
	FTransform Hand = InGun(HandBone);
	FTransform Joints[5][3];
	FVector Tips[5];
	for (int32 D = 0; D < 5; ++D)
	{
		for (int32 K = 0; K < 3; ++K)
		{
			const FName Bone = BakeBone(BakeDigits[D], K + 1, Side);
			if (Body.GetBoneIndex(Bone) == INDEX_NONE)
			{
				return false;
			}
			Joints[D][K] = InGun(Bone);
		}
		Tips[D] = Joints[D][2].GetLocation() + (Joints[D][2].GetLocation() - Joints[D][1].GetLocation()) * BakeTipShare;
	}

	// palm normal from the finger bases (left: across x along, right: along x across)
	const FVector Along = Joints[2][0].GetLocation() - Hand.GetLocation();
	const FVector Across = Joints[1][0].GetLocation() - Joints[4][0].GetLocation();
	const FVector Palm = (bLeft ? FVector::CrossProduct(Across, Along) : FVector::CrossProduct(Along, Across)).GetSafeNormal();

	// 1. the palm out of the gun: back off against the palm's facing until wrist-to-knuckle lines and the knuckle row are
	// clear and no finger knuckle sits inside the gun (a knuckle fully inside crosses nothing, hence the inside test)
	auto PalmHits = [&](const FVector& Shift)
	{
		const FVector Wrist = Hand.GetLocation() + Shift;
		for (int32 D = 0; D < 5; ++D)
		{
			if (SegmentHits(Triangles, Wrist, Joints[D][0].GetLocation() + Shift))
			{
				return true;
			}
		}
		if (SegmentHits(Triangles, Joints[1][0].GetLocation() + Shift, Joints[4][0].GetLocation() + Shift))
		{
			return true;
		}
		// every finger must be able to open clear: a knuckle buried in the gun fails this whichever way the mesh is built
		for (int32 D = 1; D < 5; ++D)
		{
			const FVector Knuckle = Joints[D][0].GetLocation() + Shift;
			const FVector Segment = Joints[D][1].GetLocation() - Joints[D][0].GetLocation();
			const FVector Axis = FVector::CrossProduct(Segment.GetSafeNormal(), Palm).GetSafeNormal();
			const FVector Opened = Knuckle + FQuat(Axis, FMath::DegreesToRadians(BakeFingerOpen)).RotateVector(Segment);
			if (SegmentHits(Triangles, Knuckle, Opened) || IsInside(Triangles, Knuckle))
			{
				return true;
			}
		}
		return false;
	};
	FVector Offset = FVector::ZeroVector;
	for (int32 Try = 0; Try < BakePalmTries && PalmHits(Offset); ++Try)
	{
		Offset -= Palm * BakePalmStep;
	}
	Hand.AddToTranslation(Offset);
	for (int32 D = 0; D < 5; ++D)
	{
		for (FTransform& Joint : Joints[D])
		{
			Joint.AddToTranslation(Offset);
		}
		Tips[D] += Offset;
	}

	// 2. a power grip built on this gun (the clip's finger spread and thumb belong to another grip and another hand angle):
	// the four fingers parallel to the middle one, each curled joint by joint from slightly open until it rests on the
	// surface; the thumb laid forward along the bore on the gun's side of the hand, then closed onto it
	auto Turn = [&](int32 D, int32 K, const FQuat& Rotation)
	{
		const FVector Pivot = Joints[D][K].GetLocation();
		for (int32 I = K; I < 3; ++I)
		{
			Joints[D][I].SetRotation((Rotation * Joints[D][I].GetRotation()).GetNormalized());
			if (I > K)
			{
				Joints[D][I].SetLocation(Pivot + Rotation.RotateVector(Joints[D][I].GetLocation() - Pivot));
			}
		}
		Tips[D] = Pivot + Rotation.RotateVector(Tips[D] - Pivot);
	};
	auto Touches = [&](int32 D, int32 K, const FVector& Axis, float Degrees)
	{
		const FQuat Rotation(Axis, FMath::DegreesToRadians(Degrees));
		const FVector Pivot = Joints[D][K].GetLocation();
		FVector Previous = Pivot;
		for (int32 I = K + 1; I < 4; ++I)
		{
			const FVector Q = Pivot + Rotation.RotateVector((I < 3 ? Joints[D][I].GetLocation() : Tips[D]) - Pivot);
			if (SegmentHits(Triangles, Previous, Q))
			{
				return true;
			}
			Previous = Q;
		}
		return false;
	};
	// closes joint K of digit D about Axis until it first touches (from Open for the base joint); inside: opens until clear
	auto Close = [&](int32 D, int32 K, const FVector& Axis, float Open, float Max, bool bOnlyOnContact = false)
	{
		float From = K == 0 ? Open : 0.0f;
		if (Touches(D, K, Axis, From))
		{
			for (float Degrees = From - BakeFingerStep; Degrees >= From - 30.0f; Degrees -= BakeFingerStep)
			{
				if (!Touches(D, K, Axis, Degrees))
				{
					Turn(D, K, FQuat(Axis, FMath::DegreesToRadians(Degrees)));
					Out.Report.Appendf(TEXT(" %.0f"), Degrees);
					return;
				}
			}
			Out.Report.Append(TEXT(" in"));
			return;
		}
		float Clear = From;
		bool bContact = false;
		for (float Degrees = From + BakeFingerStep; Degrees <= Max; Degrees += BakeFingerStep)
		{
			if (Touches(D, K, Axis, Degrees))
			{
				bContact = true;
				break;
			}
			Clear = Degrees;
		}
		if (bContact || (K > 0 && !bOnlyOnContact))
		{
			Turn(D, K, FQuat(Axis, FMath::DegreesToRadians(Clear)));
			Out.Report.Appendf(TEXT(" %.0f"), Clear);
		}
		else
		{
			Out.Report.Append(TEXT(" -")); // the finger does not reach the gun: left as the clip has it
		}
	};

	const FVector MiddleDirection = (Joints[2][1].GetLocation() - Joints[2][0].GetLocation()).GetSafeNormal();
	for (int32 D = 1; D < 5; ++D)
	{
		Out.Report.Appendf(TEXT(" | %s"), BakeDigits[D]);
		if (D != 2)
		{
			Turn(D, 0, FQuat::FindBetweenNormals((Joints[D][1].GetLocation() - Joints[D][0].GetLocation()).GetSafeNormal(), MiddleDirection));
		}
		const FVector Axis = FVector::CrossProduct(MiddleDirection, Palm).GetSafeNormal();
		for (int32 K = 0; K < 3; ++K)
		{
			Close(D, K, Axis, BakeFingerOpen, BakeFingerClose);
		}
	}

	// thumb: along the bore, leaning toward the gun beside it, then closed onto the gun only if it reaches (a thumb that
	// touches nothing stays straight; bending it "toward the palm" would point it at the sky on a palm-up support hand)
	Out.Report.Append(TEXT(" | thumb"));
	const FVector ThumbBase = Joints[0][0].GetLocation();
	FVector Near = FVector::ZeroVector;
	int32 NearCount = 0;
	for (const FVector& Corner : Triangles.Corners)
	{
		if (FVector::DistSquared(Corner, ThumbBase) < FMath::Square(BakeNearRadius))
		{
			Near += Corner;
			++NearCount;
		}
	}
	const FVector Bore = GunForward.GetSafeNormal();
	const FVector Toward = NearCount > 0 ? FVector::VectorPlaneProject(Near / NearCount - ThumbBase, Bore).GetSafeNormal() : Palm;
	const FVector ThumbWant = (Bore + Toward * BakeThumbLean).GetSafeNormal();
	const FVector ThumbNow = (Tips[0] - ThumbBase).GetSafeNormal();
	if (!ThumbWant.IsNearlyZero() && !ThumbNow.IsNearlyZero() && !Toward.IsNearlyZero())
	{
		Turn(0, 0, FQuat::FindBetweenNormals(ThumbNow, ThumbWant));
		const FVector ThumbAxis = FVector::CrossProduct(ThumbWant, Toward).GetSafeNormal();
		for (int32 K = 1; K < 3; ++K)
		{
			Close(0, K, ThumbAxis, 0.0f, BakeThumbClose, true);
		}
	}

	// 3. relative to the moved hand, so the pose follows the hand wherever the arm IK puts it
	for (int32 D = 0; D < 5; ++D)
	{
		for (int32 K = 0; K < 3; ++K)
		{
			Out.Bones.Add(BakeBone(BakeDigits[D], K + 1, Side));
			Out.RelativeToHand.Add(Joints[D][K].GetRelativeTransform(Hand));
		}
	}
	Out.PalmOffset = Offset;
	Out.bValid = true;
	return true;
}
