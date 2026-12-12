#include "Modules/ModuleManager.h"
#include "SproutDriftDetails.h"

class FMyProject4Module : public FDefaultGameModuleImpl
{
#if WITH_EDITOR
	void StartupModule() override
	{
		if (!IsRunningCommandlet())
		{
			RegisterSproutDriftDetails();
		}
	}

	void ShutdownModule() override
	{
		if (!IsRunningCommandlet())
		{
			UnregisterSproutDriftDetails();
		}
	}
#endif
};

IMPLEMENT_PRIMARY_GAME_MODULE(FMyProject4Module, MyProject4, "MyProject4");
