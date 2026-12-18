#include "GrabSetting.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/AssetManager.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogGrabSetting, Log, All);

namespace LedgeGrab
{
namespace
{
constexpr auto Key = TEXT("LedgeGrab.Enabled");
TStrongObjectPtr<UObject> Definition;

bool SetField(UObject* Object, FName Name, const TCHAR* Text)
{
    auto* Property = Object->GetClass()->FindPropertyByName(Name);
    return Property && Property->ImportText_Direct(Text, Property->ContainerPtrToValuePtr<void>(Object),
                                                     Object, PPF_None);
}

bool RegisterOption()
{
    auto* SettingClass = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGUserSetting"));
    auto* CheckClass = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGUserSetting_CheckBox"));
    if (!SettingClass || !CheckClass) return false;

    // Build a native Gameplay > General option before the game gathers its
    // user settings. Let the options menu handle Apply, Revert and defaults.
    auto* Package = CreatePackage(TEXT("/Game/LedgeGrab/US_LedgeGrab"));
    auto* Setting = NewObject<UObject>(Package, SettingClass, TEXT("US_LedgeGrab"), RF_Public | RF_Standalone);
    auto* Selector = NewObject<UObject>(Setting, CheckClass);
    const auto* Field = FindFProperty<FObjectPropertyBase>(SettingClass, TEXT("ValueSelector"));
    if (!Field || !SetField(Selector, TEXT("DefaultCheckBoxValue"), TEXT("True"))) return false;
    Field->SetObjectPropertyValue_InContainer(Setting, Selector);
    if (!SetField(Setting, TEXT("StrId"), Key)
        || !SetField(Setting, TEXT("DisplayName"), TEXT("Enable Ledge Grab"))
        || !SetField(Setting, TEXT("ToolTip"), TEXT("Catch reachable ledges after jumping and pull yourself up. Also enables first-person camera clearance near walls."))
        || !SetField(Setting, TEXT("UseCVar"), TEXT("True"))
        || !SetField(Setting, TEXT("ShowInBuilds"), TEXT("IIB_PublicBuilds"))
        || !SetField(Setting, TEXT("ManagerTypeAvailability"), TEXT("/Script/FactoryGame.FGGameUserSettings"))
        || !SetField(Setting, TEXT("ApplyType"), TEXT("/Script/FactoryGame.FGUserSettingApplyType"))
        || !SetField(Setting, TEXT("WidgetsToCreate"), TEXT("((CategoryClass=\"/Game/FactoryGame/Settings/OptionsMenu/Gameplay/USC_Gameplay.USC_Gameplay_C\",")
             TEXT("SubCategoryClass=\"/Game/FactoryGame/Settings/OptionsMenu/Gameplay/USubC_Gameplay_General.USubC_Gameplay_General_C\",MenuPriority=14))")))
        return false;
    Definition.Reset(Setting);
    // FactoryGame queries the asset registry when resolving primary
    // settings. Register both views of the same in-memory data asset.
    const FAssetData Data(Setting);
    FAssetRegistryState State;
    State.AddAssetData(new FAssetData(Data));
    IAssetRegistry::GetChecked().AppendState(State);
    return UAssetManager::Get().RegisterSpecificPrimaryAsset(Setting->GetPrimaryAssetId(), Data);
}
}

void RegisterSetting()
{
    if (!IsRunningDedicatedServer() && !RegisterOption())
    {
        UE_LOG(LogGrabSetting, Warning, TEXT("Could not register Enable Ledge Grab in Gameplay options"));
    }
}

void ClearSetting()
{
    Definition.Reset();
}

bool IsEnabled()
{
    static const IConsoleVariable* Value = nullptr;
    if (!Value) Value = IConsoleManager::Get().FindConsoleVariable(Key);
    return !Value || Value->GetBool();
}
}
