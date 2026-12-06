#include "History/CopiedEntities.h"

#include "Json/JsonFormat.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"

#include <algorithm>

void FCopiedEntities::NoteCopied(const FJsonValue& Document, int64 NextId)
{
	Text = FJsonWriter::Write(Document, EJsonFormat::Compact);
	IdLimit = NextId;
	// The document is of the scene as it is now, whatever state the history was put into before.
	RestoredNextId.reset();
	bWasCopiedInGame = false;
}

void FCopiedEntities::NoteCopiedInGame(const FJsonValue& Document, int64 NextId)
{
	NoteCopied(Document, NextId);
	bWasCopiedInGame = true;
}

void FCopiedEntities::NoteStateRestored(int64 NextId)
{
	RestoredNextId = NextId;
}

void FCopiedEntities::NoteStepRecorded()
{
	if (RestoredNextId.has_value())
	{
		IdLimit = std::min(IdLimit, *RestoredNextId);
		RestoredNextId.reset();
	}
}

void FCopiedEntities::NoteGameStopped(int64 NextId)
{
	if (bWasCopiedInGame)
	{
		IdLimit = std::min(IdLimit, NextId);
		bWasCopiedInGame = false;
	}
}

void FCopiedEntities::Forget()
{
	*this = FCopiedEntities();
}

int64 FCopiedEntities::FindSharedIdLimit(const FJsonValue& Document) const
{
	const bool bIsCopiedLast = !Text.empty() && FJsonWriter::Write(Document, EJsonFormat::Compact) == Text;
	if (!bIsCopiedLast)
	{
		return 0;
	}
	return RestoredNextId.has_value() ? std::min(IdLimit, *RestoredNextId) : IdLimit;
}
