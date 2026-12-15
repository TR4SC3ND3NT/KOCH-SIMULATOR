// See KochSaveGame.h.

#include "Save/KochSaveGame.h"

const FKochSavedChapter* UKochSaveGame::FindChapter(FName CheckpointId) const
{
	return Chapters.FindByPredicate([CheckpointId](const FKochSavedChapter& Chapter) { return Chapter.Run.CheckpointId == CheckpointId; });
}

FKochSavedChapter& UKochSaveGame::FindOrAddChapter(FName CheckpointId, int32 Order)
{
	if (FKochSavedChapter* Found = Chapters.FindByPredicate([CheckpointId](const FKochSavedChapter& Chapter) { return Chapter.Run.CheckpointId == CheckpointId; }))
	{
		return *Found;
	}
	int32 Index = 0;
	while (Index < Chapters.Num() && Chapters[Index].Run.CheckpointOrder <= Order)
	{
		++Index;
	}
	FKochSavedChapter& Chapter = Chapters.InsertDefaulted_GetRef(Index);
	Chapter.Run.CheckpointId = CheckpointId;
	Chapter.Run.CheckpointOrder = Order;
	return Chapter;
}
