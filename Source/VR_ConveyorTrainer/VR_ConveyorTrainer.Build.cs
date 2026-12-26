using UnrealBuildTool;

public class VR_ConveyorTrainer : ModuleRules
{
	public VR_ConveyorTrainer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// Compile each file on its own: several of them use the same short constant names.
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "HeadMountedDisplay", "EnhancedInput", "Slate", "SlateCore" });
	}
}
