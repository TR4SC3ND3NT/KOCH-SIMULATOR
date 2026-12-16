// See KochCinematicData.h.

#include "Narrative/KochCinematicData.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneObjectBindingID.h"

bool UKochCinematicData::TagSequenceBinding(ULevelSequence* Sequence, FGuid BindingGuid, FName Tag)
{
	UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!Scene || !BindingGuid.IsValid() || Tag.IsNone())
	{
		return false;
	}
	Scene->Modify();
	Scene->TagBinding(Tag, UE::MovieScene::FFixedObjectBindingID(BindingGuid, MovieSceneSequenceID::Root));
	return true;
}
