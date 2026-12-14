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
	constexpr float BakeFingerOpen = -35.0f;   // degrees a finger's knuckle may open before closing on the gun
	constexpr float BakeFingerOpenMore = -60.0f; // tried when the finger starts inside the gun
	constexpr float BakeFingerClose = 100.0f;  // degrees a joint may flex at most
	constexpr float BakeFingerStep = 4.0f;     // degrees per search step before bisection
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

bool KochGrip::BakeHand(const USkeletalMeshComponent& Body, const FTransform& GunWorld, const FTriangles& Triangles, const TCHAR* Side, FBakedHand& Out)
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

	// 2. each digit closes on the gun joint by joint: the knuckle until the finger first touches, then the next joints
	for (int32 D = 0; D < 5; ++D)
	{
		Out.Report.Appendf(TEXT(" | %s"), BakeDigits[D]);
		FVector P[4] = { Joints[D][0].GetLocation(), Joints[D][1].GetLocation(), Joints[D][2].GetLocation(), Tips[D] };
		const FVector Axis = FVector::CrossProduct((P[1] - P[0]).GetSafeNormal(), Palm).GetSafeNormal();
		if (Axis.IsNearlyZero())
		{
			continue;
		}
		auto Touches = [&](int32 K, float Degrees)
		{
			const FQuat Turn(Axis, FMath::DegreesToRadians(Degrees));
			FVector Previous = P[K];
			for (int32 I = K + 1; I < 4; ++I)
			{
				const FVector Q = P[K] + Turn.RotateVector(P[I] - P[K]);
				if (SegmentHits(Triangles, Previous, Q))
				{
					return true;
				}
				Previous = Q;
			}
			return false;
		};
		for (int32 K = 0; K < 3; ++K)
		{
			float Start = K == 0 ? BakeFingerOpen : 0.0f;
			if (Touches(K, Start))
			{
				if (K != 0 || Touches(K, BakeFingerOpenMore))
				{
					Out.Report.Append(TEXT(" in"));
					continue; // in contact from here on (or stuck inside): leave this joint
				}
				Start = BakeFingerOpenMore;
			}
			float Open = Start;
			float Closed = Start;
			bool bContact = false;
			for (float Degrees = Start + BakeFingerStep; Degrees <= BakeFingerClose; Degrees += BakeFingerStep)
			{
				if (Touches(K, Degrees))
				{
					Closed = Degrees;
					bContact = true;
					break;
				}
				Open = Degrees;
			}
			if (!bContact && K == 0)
			{
				Out.Report.Append(TEXT(" -"));
				break; // this digit does not reach the gun: it keeps the clip's pose
			}
			if (bContact)
			{
				for (int32 Step = 0; Step < 6; ++Step)
				{
					const float Mid = (Open + Closed) * 0.5f;
					(Touches(K, Mid) ? Closed : Open) = Mid;
				}
			}
			Out.Report.Appendf(TEXT(" %.0f"), Open);
			const FQuat Turn(Axis, FMath::DegreesToRadians(Open));
			for (int32 I = K + 1; I < 4; ++I)
			{
				P[I] = P[K] + Turn.RotateVector(P[I] - P[K]);
			}
			for (int32 I = K; I < 3; ++I)
			{
				Joints[D][I].SetRotation((Turn * Joints[D][I].GetRotation()).GetNormalized());
				Joints[D][I].SetLocation(P[I]);
			}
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
