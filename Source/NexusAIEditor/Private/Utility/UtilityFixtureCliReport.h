#pragma once

#include "Utility/UtilityFixtureReport.h"

namespace Nexus::Utility
{
class FUtilityFixtureCliReport
{
public:
	explicit FUtilityFixtureCliReport(bool bWriteReport);
	void Add(const FString& Path, const FUtilityFixtureReport& Set);
	[[nodiscard]] int32 Finish(const FString& Filename);

	static constexpr int32 Passed = 0;
	static constexpr int32 Failed = 1;
	static constexpr int32 Invalid = 2;

private:
	void Line(const FString& Text);
	[[nodiscard]] static const TCHAR* Explain(const FUtilityFixtureResult& Result);
	[[nodiscard]] static FString FixtureLine(int32 Set, const FUtilityFixtureResult& Result);

	FString TextReport;
	int32 PassCount = 0;
	int32 FailCount = 0;
	int32 InvalidCount = 0;
	bool bKeepText = false;
};
}
