#include "GrabSetting.h"
#include "SettingText.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/AssetManager.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/PolyglotTextData.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogGrabSetting, Log, All);

namespace LedgeGrab
{
namespace
{
constexpr auto MainKey = TEXT("LedgeGrab.Enabled");
constexpr auto AirKey = TEXT("LedgeGrab.Airborne");
TArray<TStrongObjectPtr<UObject>> Definitions;

bool SetField(UObject* Object, FName Name, const TCHAR* Text)
{
    auto* Property = Object->GetClass()->FindPropertyByName(Name);
    return Property && Property->ImportText_Direct(Text, Property->ContainerPtrToValuePtr<void>(Object),
                                                     Object, PPF_None);
}

using FTextColumn = const TCHAR* FSettingText::*;

bool SetLocalizedText(UObject* Setting, FName Field, const FString& Key, FTextColumn Column)
{
    auto* Property = FindFProperty<FTextProperty>(Setting->GetClass(), Field);
    if (!Property) return false;

    // Keep the text identity on the asset so existing FText copies follow
    // language changes, including Satisfactory's quick language switch.
    FPolyglotTextData Text(ELocalizedTextSourceCategory::Game, TEXT("LedgeGrab"), Key,
                           English.*Column, English.Culture);
    for (const auto& Row : Translations) Text.AddLocalizedString(Row.Culture, Row.*Column);
    Property->SetPropertyValue_InContainer(Setting, Text.GetText());
    return true;
}

bool RegisterOption(const TCHAR* AssetName, const TCHAR* Key, FTextColumn Label, FTextColumn Hint, int32 Priority)
{
    auto* SettingClass = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGUserSetting"));
    auto* CheckClass = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGUserSetting_CheckBox"));
    if (!SettingClass || !CheckClass) return false;

    // Build a native Gameplay > General option before the game gathers its
    // user settings. Let the options menu handle Apply, Revert and defaults.
    auto* Package = CreatePackage(*(FString(TEXT("/Game/LedgeGrab/")) + AssetName));
    auto* Setting = NewObject<UObject>(Package, SettingClass, FName(AssetName), RF_Public | RF_Standalone);
    auto* Selector = NewObject<UObject>(Setting, CheckClass);
    const auto* Field = FindFProperty<FObjectPropertyBase>(SettingClass, TEXT("ValueSelector"));
    if (!Field || !SetField(Selector, TEXT("DefaultCheckBoxValue"), TEXT("True"))) return false;
    Field->SetObjectPropertyValue_InContainer(Setting, Selector);
    const FString Location = FString::Printf(
        TEXT("((CategoryClass=\"/Game/FactoryGame/Settings/OptionsMenu/Gameplay/USC_Gameplay.USC_Gameplay_C\",")
        TEXT("SubCategoryClass=\"/Game/FactoryGame/Settings/OptionsMenu/Gameplay/USubC_Gameplay_General.USubC_Gameplay_General_C\",MenuPriority=%d))"), Priority);
    if (!SetField(Setting, TEXT("StrId"), Key)
        || !SetLocalizedText(Setting, TEXT("DisplayName"), FString(Key) + TEXT(".Label"), Label)
        || !SetLocalizedText(Setting, TEXT("ToolTip"), FString(Key) + TEXT(".Hint"), Hint)
        || !SetField(Setting, TEXT("UseCVar"), TEXT("True"))
        || !SetField(Setting, TEXT("ShowInBuilds"), TEXT("IIB_PublicBuilds"))
        || !SetField(Setting, TEXT("ManagerTypeAvailability"), TEXT("/Script/FactoryGame.FGGameUserSettings"))
        || !SetField(Setting, TEXT("ApplyType"), TEXT("/Script/FactoryGame.FGUserSettingApplyType"))
        || !SetField(Setting, TEXT("WidgetsToCreate"), *Location))
        return false;
    Definitions.Emplace(Setting);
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
    if (IsRunningDedicatedServer()) return;
    if (!RegisterOption(TEXT("US_LedgeGrab"), MainKey,
                        &FSettingText::MainLabel, &FSettingText::MainHint, 14))
    {
        UE_LOG(LogGrabSetting, Warning, TEXT("Could not register Enable Ledge Grab in Gameplay options"));
    }
    if (!RegisterOption(TEXT("US_LedgeGrabAirborne"), AirKey,
                        &FSettingText::AirLabel, &FSettingText::AirHint, 15))
    {
        UE_LOG(LogGrabSetting, Warning, TEXT("Could not register airborne grabs in Gameplay options"));
    }
}

void ClearSetting()
{
    Definitions.Reset();
}

bool IsEnabled()
{
    static const IConsoleVariable* Value = nullptr;
    if (!Value) Value = IConsoleManager::Get().FindConsoleVariable(MainKey);
    return !Value || Value->GetBool();
}

bool IsAirGrabEnabled()
{
    static const IConsoleVariable* Value = nullptr;
    if (!Value) Value = IConsoleManager::Get().FindConsoleVariable(AirKey);
    return !Value || Value->GetBool();
}
}
