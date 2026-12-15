#pragma once

#include "Utility/UtilityEditorPresentation.h"
#include "Input/Reply.h"
#include "Templates/SharedPointer.h"

class IPropertyHandle;
class SWidget;

namespace Nexus::Utility
{
DECLARE_DELEGATE_RetVal_TwoParams(FReply, FOnUtilityPickerCreate, EUtilityEditorItemKind, TSharedRef<IPropertyHandle>);

class FUtilityProfileDetails
{
public:
	[[nodiscard]] static TSharedRef<SWidget> MakeValue(const TSharedRef<IPropertyHandle>& Handle, FOnUtilityPickerCreate Create = {});
};
}
