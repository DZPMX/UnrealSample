#include "FoliageBakerBakeReport.h"

namespace
{
	// Every entry starts on its own line, indented under the opening line.
	const TCHAR* const EntrySeparator = TEXT("\n  ");
	const TCHAR* const LabelSeparator = TEXT(": ");
}

FFoliageBakerBakeReport::FFoliageBakerBakeReport(FString InOpening)
	: Opening(MoveTemp(InOpening))
{
}

void FFoliageBakerBakeReport::Add(const FString& Label, const FString& Value)
{
	Entries.Add({ Label, Value });
}

void FFoliageBakerBakeReport::AddLine(const FString& Line)
{
	Entries.Add({ FString(), Line });
}

const FString& FFoliageBakerBakeReport::GetOpening() const
{
	return Opening;
}

const TArray<FFoliageBakerBakeReport::FEntry>&
FFoliageBakerBakeReport::GetEntries() const
{
	return Entries;
}

FString FFoliageBakerBakeReport::ToString() const
{
	FString Text = Opening;
	for (const FEntry& Entry : Entries)
	{
		Text += EntrySeparator;
		if (!Entry.Label.IsEmpty())
		{
			Text += Entry.Label;
			Text += LabelSeparator;
		}
		Text += Entry.Value;
	}
	return Text;
}

FString FFoliageBakerBakeReport::MakeFailure(
	const FString& Subject,
	const FString& Reason)
{
	FFoliageBakerBakeReport Report(Subject);
	Report.Add(TEXT("failed"), Reason);
	return Report.ToString();
}
