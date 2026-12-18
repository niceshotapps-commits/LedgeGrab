using UnrealBuildTool;

public class FactoryGameEGSTarget : LedgeGrabClientTarget
{
    public FactoryGameEGSTarget(TargetInfo target) : base(target)
    {
        GlobalDefinitions.Add("STOREFRONT_ID=epic");
        bUseLauncherChecks = true;
    }
}
