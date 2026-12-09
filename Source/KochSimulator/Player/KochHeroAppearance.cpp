// See KochHeroAppearance.h.

#include "Player/KochHeroAppearance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"

bool UKochHeroAppearance::CopyMeshSocket(USkeletalMesh* Mesh, const USkeletalMesh* SourceMesh, FName SocketName)
{
#if WITH_EDITOR
	// editor scripts only: USkeletalMesh::AddSocket does not exist in game builds
	const USkeletalMeshSocket* Source = SourceMesh ? SourceMesh->FindSocket(SocketName) : nullptr;
	if (!Mesh || !Source)
	{
		return false;
	}
	USkeletalMeshSocket* Socket = Mesh->FindSocket(SocketName);
	if (!Socket || Socket->GetOuter() != Mesh)
	{
		Socket = NewObject<USkeletalMeshSocket>(Mesh);
		Socket->SocketName = SocketName;
		Mesh->AddSocket(Socket, false);
	}
	Mesh->Modify();
	Socket->BoneName = Source->BoneName;
	Socket->RelativeLocation = Source->RelativeLocation;
	Socket->RelativeRotation = Source->RelativeRotation;
	Socket->RelativeScale = Source->RelativeScale;
	return true;
#else
	return false;
#endif
}
