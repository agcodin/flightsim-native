#pragma once

#include "CoreMinimal.h"

/** How numbers and taxiway names are read on the radio, for the HUD's ATC and the AI traffic. */
namespace FlightRadio
{
	/** A number read digit by digit, as controllers read headings, winds and runways: "two five zero". */
	inline FString Digits(const FString& In)
	{
		static const TCHAR* Names[] = { TEXT("zero"), TEXT("one"), TEXT("two"), TEXT("three"), TEXT("four"), TEXT("five"), TEXT("six"), TEXT("seven"), TEXT("eight"), TEXT("niner") };
		TArray<FString> Words;
		for (const TCHAR C : In)
		{
			if (FChar::IsDigit(C))
			{
				Words.Add(Names[C - '0']);
			}
			else if (C == 'L')
			{
				Words.Add(TEXT("left"));
			}
			else if (C == 'R')
			{
				Words.Add(TEXT("right"));
			}
			else if (C == 'C')
			{
				Words.Add(TEXT("center"));
			}
		}
		return FString::Join(Words, TEXT(" "));
	}

	/** Taxiway names as spoken: letters in the phonetic alphabet, numbers as digits. */
	inline FString Phonetic(const FString& Ref)
	{
		static const TCHAR* Alpha[] = { TEXT("alpha"), TEXT("bravo"), TEXT("charlie"), TEXT("delta"), TEXT("echo"), TEXT("foxtrot"), TEXT("golf"),
			TEXT("hotel"), TEXT("india"), TEXT("juliet"), TEXT("kilo"), TEXT("lima"), TEXT("mike"), TEXT("november"), TEXT("oscar"), TEXT("papa"),
			TEXT("quebec"), TEXT("romeo"), TEXT("sierra"), TEXT("tango"), TEXT("uniform"), TEXT("victor"), TEXT("whiskey"), TEXT("x-ray"),
			TEXT("yankee"), TEXT("zulu") };
		TArray<FString> Words;
		for (const TCHAR C : Ref.ToUpper())
		{
			if (C >= 'A' && C <= 'Z')
			{
				Words.Add(Alpha[C - 'A']);
			}
			else if (FChar::IsDigit(C))
			{
				Words.Add(Digits(FString(1, &C)));
			}
		}
		return FString::Join(Words, TEXT(" "));
	}
}
