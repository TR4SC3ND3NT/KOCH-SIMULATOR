// Automation tests for the story/UI glue: Ink knot naming, subtitle reading time, look-settings input tuning, settings clamps.
// Run: UnrealEditor-Cmd KochSimulator.uproject -ExecCmds="Automation RunTests KochSimulator.StoryUI;Quit" -unattended -nullrhi

#include "Misc/AutomationTest.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Narrative/KochInkDialogue.h"
#include "Narrative/KochNarrativeSubsystem.h"
#include "UI/KochGameUserSettings.h"
#include "UI/KochLookInputModifier.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKochStoryTextTest, "KochSimulator.StoryUI.StoryText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKochStoryTextTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("event -> knot"), UKochInkDialogue::KnotForEvent(TEXT("Gate.Refused")), FString(TEXT("gate_refused")));
	TestEqual(TEXT("two dots"), UKochInkDialogue::KnotForEvent(TEXT("Prologue.End.Card")), FString(TEXT("prologue_end_card")));
	TestEqual(TEXT("short line reads 2 s"), UKochNarrativeSubsystem::ReadingTime(FText::FromString(TEXT("Hey."))), 2.0f);
	TestEqual(TEXT("long line caps at 8 s"), UKochNarrativeSubsystem::ReadingTime(FText::FromString(FString::ChrN(400, TEXT('a')))), 8.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKochLookTuningTest, "KochSimulator.StoryUI.LookTuning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKochLookTuningTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("mouse is a look key"), UKochLookInputModifier::IsLookKey(EKeys::Mouse2D));
	TestTrue(TEXT("right stick is a look key"), UKochLookInputModifier::IsLookKey(EKeys::Gamepad_RightY));
	TestFalse(TEXT("W is not"), UKochLookInputModifier::IsLookKey(EKeys::W));

	UInputAction* Look = NewObject<UInputAction>(GetTransientPackage());
	UInputAction* Move = NewObject<UInputAction>(GetTransientPackage());
	UInputMappingContext* Source = NewObject<UInputMappingContext>(GetTransientPackage());
	Source->MapKey(Look, EKeys::Mouse2D);
	Source->MapKey(Move, EKeys::W);

	UInputMappingContext* Tuned = UKochLookInputModifier::MakeTunedCopy(Source, GetTransientPackage());
	TestTrue(TEXT("look context is copied"), Tuned != nullptr && Tuned != Source);
	TestEqual(TEXT("source keeps no modifier"), Source->GetMappings()[0].Modifiers.Num(), 0);
	if (Tuned && Tuned->GetMappings().Num() == 2)
	{
		TestTrue(TEXT("mouse mapping tuned"), Tuned->GetMappings()[0].Modifiers.Num() == 1 && Tuned->GetMappings()[0].Modifiers[0]->IsA<UKochLookInputModifier>());
		TestEqual(TEXT("move mapping untouched"), Tuned->GetMappings()[1].Modifiers.Num(), 0);
	}
	else
	{
		AddError(TEXT("tuned copy lost mappings"));
	}

	UInputMappingContext* MoveOnly = NewObject<UInputMappingContext>(GetTransientPackage());
	MoveOnly->MapKey(Move, EKeys::W);
	TestTrue(TEXT("context without look keys is used as is"), UKochLookInputModifier::MakeTunedCopy(MoveOnly, GetTransientPackage()) == MoveOnly);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKochSettingsClampTest, "KochSimulator.StoryUI.SettingsClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKochSettingsClampTest::RunTest(const FString& Parameters)
{
	UKochGameUserSettings* Settings = NewObject<UKochGameUserSettings>(GetTransientPackage());
	Settings->SetFieldOfView(300.0f);
	TestEqual(TEXT("FOV max"), Settings->GetFieldOfView(), UKochGameUserSettings::MaxFieldOfView);
	Settings->SetRenderScale(20.0f);
	TestEqual(TEXT("render scale floor"), Settings->GetRenderScale(), 50.0f);
	Settings->SetRenderScale(0.0f);
	TestEqual(TEXT("render scale auto"), Settings->GetRenderScale(), 0.0f);
	Settings->SetVolume(EKochVolume::Music, 2.0f);
	TestEqual(TEXT("volume max"), Settings->GetVolume(EKochVolume::Music), 1.0f);
	Settings->SetToDefaults();
	TestEqual(TEXT("defaults FOV"), Settings->GetFieldOfView(), UKochGameUserSettings::DesignFieldOfView);
	return true;
}

#endif
