#pragma once

#include "CoreMinimal.h"

/**
 * A bake report as ordered entries: an opening line that names what was
 * baked, then one entry per reported fact. Bakers add entries; ToString is the
 * one place that lays the report out as text.
 */
class FOLIAGEBAKERCORE_API FFoliageBakerBakeReport final
{
public:
	struct FEntry
	{
		// Empty for an entry that is a plain line.
		FString Label;
		FString Value;
	};

	/**
	 * Opening starts the report: the Static Mesh name, optionally followed by
	 * text that a shared summary function has already laid out.
	 */
	explicit FFoliageBakerBakeReport(FString InOpening);

	/** A labelled fact, laid out as "label: value". */
	void Add(const FString& Label, const FString& Value);

	/** A fact that needs no label. */
	void AddLine(const FString& Line);

	const FString& GetOpening() const;
	const TArray<FEntry>& GetEntries() const;

	FString ToString() const;

	/** The report of a bake that stopped: the subject and why it failed. */
	static FString MakeFailure(const FString& Subject, const FString& Reason);

private:
	FString Opening;
	TArray<FEntry> Entries;
};
