// CONTACT - tests: the replay list on the menu shows real files and deleting one can never reach outside the replay folder.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactReplay.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactReplayFilesTest, "Contact.Replay.ListShowsRealFilesAndDeleteStaysInsideTheReplayFolder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FContactReplayFilesTest::RunTest(const FString& Parameters)
{
	const FString Name = TEXT("zz_autotest_listing");
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Demos");
	const FString File = Dir / (Name + TEXT(".replay"));
	const FString Outside = FPaths::ProjectSavedDir() / TEXT("zz_autotest_outside.txt");
	IFileManager::Get().MakeDirectory(*Dir, true);
	TestTrue(TEXT("a probe replay file can be written"), FFileHelper::SaveStringToFile(TEXT("0123456789"), *File));
	TestTrue(TEXT("a probe file outside the folder can be written"), FFileHelper::SaveStringToFile(TEXT("keep"), *Outside));

	bool bFound = false;
	for (const UContactReplaySubsystem::FReplayInfo& I : UContactReplaySubsystem::ListReplays())
	{
		if (I.Name == Name) { bFound = true; TestTrue(TEXT("its size is the file's size"), I.SizeBytes >= 10); }
	}
	TestTrue(TEXT("the list contains the file on disk"), bFound);

	TestTrue(TEXT("a path is refused"), !UContactReplaySubsystem::DeleteReplay(TEXT("../zz_autotest_outside")));
	TestTrue(TEXT("a slash is refused"), !UContactReplaySubsystem::DeleteReplay(TEXT("a/b")));
	TestTrue(TEXT("a backslash is refused"), !UContactReplaySubsystem::DeleteReplay(TEXT("a\\b")));
	TestTrue(TEXT("an empty name is refused"), !UContactReplaySubsystem::DeleteReplay(FString()));
	TestTrue(TEXT("the file outside the folder is untouched"), IFileManager::Get().FileExists(*Outside));

	TestTrue(TEXT("a plain name deletes the replay"), UContactReplaySubsystem::DeleteReplay(Name));
	TestTrue(TEXT("and it is gone"), !IFileManager::Get().FileExists(*File));
	IFileManager::Get().Delete(*Outside, false, true, true);
	return true;
}

#endif
