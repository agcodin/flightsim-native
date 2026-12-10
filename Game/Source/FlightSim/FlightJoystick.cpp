#include "FlightJoystick.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_MAC
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDKeys.h>
#endif

/** The devices IOKit reports, kept up to date by its callbacks on the reader's own run loop. */
struct FFlightJoystick::FHid
{
	mutable FCriticalSection Lock;
	TMap<void*, FJoyDevice> Devices;
#if PLATFORM_MAC
	IOHIDManagerRef Manager = nullptr;
	CFRunLoopRef Loop = nullptr;

	static void Matched(void* Ctx, IOReturn, void*, IOHIDDeviceRef Dev)
	{
		FHid* Self = static_cast<FHid*>(Ctx);
		FJoyDevice D;
		if (CFStringRef Name = CFStringRef(IOHIDDeviceGetProperty(Dev, CFSTR(kIOHIDProductKey))))
		{
			TCHAR Buf[256];
			CFIndex Len = FMath::Min<CFIndex>(CFStringGetLength(Name), 255);
			UniChar Chars[256];
			CFStringGetCharacters(Name, CFRangeMake(0, Len), Chars);
			for (CFIndex K = 0; K < Len; ++K) { Buf[K] = TCHAR(Chars[K]); }
			Buf[Len] = 0;
			D.Name = Buf;
		}
		if (D.Name.IsEmpty())
		{
			D.Name = TEXT("Joystick");
		}
		// The axes it has, centred until they report.
		if (CFArrayRef Elements = IOHIDDeviceCopyMatchingElements(Dev, nullptr, kIOHIDOptionsTypeNone))
		{
			for (CFIndex K = 0; K < CFArrayGetCount(Elements); ++K)
			{
				IOHIDElementRef E = IOHIDElementRef(CFArrayGetValueAtIndex(Elements, K));
				const uint32 Page = IOHIDElementGetUsagePage(E), Usage = IOHIDElementGetUsage(E);
				if (Page == kHIDPage_GenericDesktop && Usage >= 0x30 && Usage <= 0x37)
				{
					D.bHasAxis[Usage - 0x30] = true;
				}
			}
			CFRelease(Elements);
		}
		FScopeLock L(&Self->Lock);
		Self->Devices.Add(Dev, D);
		UE_LOG(LogTemp, Log, TEXT("JOYSTICK connected: %s"), *D.Name);
	}

	static void Removed(void* Ctx, IOReturn, void*, IOHIDDeviceRef Dev)
	{
		FHid* Self = static_cast<FHid*>(Ctx);
		FScopeLock L(&Self->Lock);
		Self->Devices.Remove(Dev);
	}

	static void Changed(void* Ctx, IOReturn, void*, IOHIDValueRef Value)
	{
		FHid* Self = static_cast<FHid*>(Ctx);
		IOHIDElementRef E = IOHIDValueGetElement(Value);
		void* Dev = IOHIDElementGetDevice(E);
		const uint32 Page = IOHIDElementGetUsagePage(E), Usage = IOHIDElementGetUsage(E);
		const CFIndex V = IOHIDValueGetIntegerValue(Value);
		FScopeLock L(&Self->Lock);
		FJoyDevice* D = Self->Devices.Find(Dev);
		if (!D)
		{
			return;
		}
		if (Page == kHIDPage_GenericDesktop && Usage >= 0x30 && Usage <= 0x37)
		{
			const CFIndex Min = IOHIDElementGetLogicalMin(E), Max = IOHIDElementGetLogicalMax(E);
			if (Max > Min)
			{
				D->Axes[Usage - 0x30] = float(FMath::Clamp(2.0 * double(V - Min) / double(Max - Min) - 1.0, -1.0, 1.0));
				D->bHasAxis[Usage - 0x30] = true;
			}
		}
		else if (Page == kHIDPage_Button && Usage >= 1 && Usage <= 32)
		{
			const uint32 Bit = 1u << (Usage - 1);
			D->Buttons = V ? (D->Buttons | Bit) : (D->Buttons & ~Bit);
		}
	}
#endif
};

FFlightJoystick& FFlightJoystick::Get()
{
	static FFlightJoystick Instance;
	return Instance;
}

void FFlightJoystick::Start()
{
	if (bStarted)
	{
		return;
	}
	bStarted = true;
	bFake = FParse::Param(FCommandLine::Get(), TEXT("FakeJoystick"));
	FCoreDelegates::OnPreExit.AddLambda([] { FFlightJoystick::Get().Stop(); });
	Load();
	Hid = MakeShared<FHid>();
#if PLATFORM_MAC
	// Joysticks (usage 4) and multi-axis controllers (8). Gamepads (5) are left to Unreal.
	TSharedPtr<FHid> H = Hid;
	Async(EAsyncExecution::Thread, [H]
	{
		H->Manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
		CFMutableArrayRef Match = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
		for (const int32 Usage : { 4, 8 })
		{
			CFMutableDictionaryRef D = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
			const int32 Page = kHIDPage_GenericDesktop;
			CFNumberRef PageN = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &Page);
			CFNumberRef UsageN = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &Usage);
			CFDictionarySetValue(D, CFSTR(kIOHIDDeviceUsagePageKey), PageN);
			CFDictionarySetValue(D, CFSTR(kIOHIDDeviceUsageKey), UsageN);
			CFArrayAppendValue(Match, D);
			CFRelease(PageN);
			CFRelease(UsageN);
			CFRelease(D);
		}
		IOHIDManagerSetDeviceMatchingMultiple(H->Manager, Match);
		CFRelease(Match);
		IOHIDManagerRegisterDeviceMatchingCallback(H->Manager, &FHid::Matched, H.Get());
		IOHIDManagerRegisterDeviceRemovalCallback(H->Manager, &FHid::Removed, H.Get());
		IOHIDManagerRegisterInputValueCallback(H->Manager, &FHid::Changed, H.Get());
		H->Loop = CFRunLoopGetCurrent();
		IOHIDManagerScheduleWithRunLoop(H->Manager, H->Loop, kCFRunLoopDefaultMode);
		const IOReturn Opened = IOHIDManagerOpen(H->Manager, kIOHIDOptionsTypeNone);
		UE_LOG(LogTemp, Log, TEXT("JOYSTICK reader %s"), Opened == kIOReturnSuccess ? TEXT("started") : TEXT("could not open the HID manager"));
		CFRunLoopRun();
		IOHIDManagerUnscheduleFromRunLoop(H->Manager, H->Loop, kCFRunLoopDefaultMode);
		IOHIDManagerClose(H->Manager, kIOHIDOptionsTypeNone);
		CFRelease(H->Manager);
	});
#endif
}

void FFlightJoystick::Stop()
{
#if PLATFORM_MAC
	if (Hid && Hid->Loop)
	{
		CFRunLoopStop(Hid->Loop);
	}
#endif
}

TArray<FJoyDevice> FFlightJoystick::Devices() const
{
	TArray<FJoyDevice> Out;
	if (Hid)
	{
		FScopeLock L(&Hid->Lock);
		Hid->Devices.GenerateValueArray(Out);
	}
	if (bFake)
	{
		// A test stick whose X, Y, twist and throttle sweep slowly.
		const double T = FPlatformTime::Seconds();
		FJoyDevice D;
		D.Name = TEXT("Test Stick");
		D.Axes[0] = float(0.6 * FMath::Sin(T * 0.7));
		D.Axes[1] = float(0.5 * FMath::Sin(T * 0.45));
		D.Axes[5] = float(0.8 * FMath::Sin(T * 0.3));
		D.Axes[2] = float(FMath::Sin(T * 0.2));
		for (const int32 A : { 0, 1, 2, 5 })
		{
			D.bHasAxis[A] = true;
		}
		Out.Add(D);
	}
	return Out;
}

const FJoyDevice* FFlightJoystick::Find(const TArray<FJoyDevice>& Now, const FString& Name) const
{
	return Now.FindByPredicate([&](const FJoyDevice& D) { return D.Name == Name; });
}

float FFlightJoystick::Shape(float V, float Deadzone, float Curve)
{
	const float A = FMath::Abs(V);
	if (A <= Deadzone)
	{
		return 0.0f;
	}
	const float S = FMath::Clamp((A - Deadzone) / FMath::Max(1.0f - Deadzone, 0.01f), 0.0f, 1.0f);
	return FMath::Sign(V) * FMath::Pow(S, FMath::Max(Curve, 0.2f));
}

bool FFlightJoystick::Value(EJoyFn Fn, float& Out) const
{
	const FJoyAxisBinding& B = Axes[int32(Fn)];
	if (!B.IsBound())
	{
		return false;
	}
	const TArray<FJoyDevice> Now = Devices();
	const FJoyDevice* D = Find(Now, B.Device);
	if (!D || B.Axis >= FJoyDevice::MaxAxes)
	{
		return false;
	}
	const float V = B.bInvert ? -D->Axes[B.Axis] : D->Axes[B.Axis];
	if (Fn == EJoyFn::Throttle || Fn == EJoyFn::BrakeLeft || Fn == EJoyFn::BrakeRight)
	{
		// Levers and toe brakes: the whole travel is 0 to 1, with the deadzone at the idle end.
		Out = FMath::Max(Shape((V + 1.0f) / 2.0f, B.Deadzone, B.Curve), 0.0f);
	}
	else
	{
		Out = Shape(V, B.Deadzone, B.Curve);
	}
	return true;
}

bool FFlightJoystick::IsButtonDown(EJoyButtonFn Fn) const
{
	const FJoyButtonBinding& B = ButtonBindings[int32(Fn)];
	if (!B.IsBound())
	{
		return false;
	}
	const TArray<FJoyDevice> Now = Devices();
	const FJoyDevice* D = Find(Now, B.Device);
	return D && (D->Buttons & (1u << B.Button)) != 0;
}

void FFlightJoystick::Learn(EJoyFn Fn)
{
	LearnFn = Fn;
	LearnButtonFn = EJoyButtonFn::Count;
	LearnFrom = Devices();
	LearnUntil = FPlatformTime::Seconds() + 8.0;
}

void FFlightJoystick::LearnButton(EJoyButtonFn Fn)
{
	LearnButtonFn = Fn;
	LearnFn = EJoyFn::Count;
	LearnFrom = Devices();
	LearnUntil = FPlatformTime::Seconds() + 8.0;
}

void FFlightJoystick::Update()
{
	const TArray<FJoyDevice> Now = Devices();
	bool bChanged = false;
	for (const FJoyDevice& D : Now)
	{
		if (!Known.Contains(D.Name))
		{
			Known.Add(D.Name);
			AutoBind(D);
			bChanged = true;
		}
	}
	if (IsLearning() && FPlatformTime::Seconds() > LearnUntil)
	{
		LearnFn = EJoyFn::Count;
		LearnButtonFn = EJoyButtonFn::Count;
	}
	if (IsLearning())
	{
		for (const FJoyDevice& D : Now)
		{
			const FJoyDevice* Was = Find(LearnFrom, D.Name);
			if (!Was)
			{
				continue;
			}
			if (LearnFn != EJoyFn::Count)
			{
				for (int32 A = 0; A < FJoyDevice::MaxAxes; ++A)
				{
					if (D.bHasAxis[A] && FMath::Abs(D.Axes[A] - Was->Axes[A]) > 0.6f)
					{
						FJoyAxisBinding& B = Axes[int32(LearnFn)];
						B.Device = D.Name;
						B.Axis = A;
						// HID sticks read -1 pushed forward, and levers -1 pushed up.
						B.bInvert = LearnFn == EJoyFn::Pitch || LearnFn == EJoyFn::Throttle;
						UE_LOG(LogTemp, Log, TEXT("JOYSTICK %s bound to %s %s"), FnName(LearnFn), *D.Name, AxisName(A));
						LearnFn = EJoyFn::Count;
						bChanged = true;
						break;
					}
				}
			}
			else
			{
				const uint32 Pressed = D.Buttons & ~Was->Buttons;
				if (Pressed)
				{
					FJoyButtonBinding& B = ButtonBindings[int32(LearnButtonFn)];
					B.Device = D.Name;
					B.Button = FMath::CountTrailingZeros(Pressed);
					UE_LOG(LogTemp, Log, TEXT("JOYSTICK %s bound to %s button %d"), ButtonFnName(LearnButtonFn), *D.Name, B.Button + 1);
					LearnButtonFn = EJoyButtonFn::Count;
					bChanged = true;
				}
			}
			if (!IsLearning())
			{
				break;
			}
		}
	}
	if (bChanged)
	{
		Save();
	}
}

void FFlightJoystick::AutoBind(const FJoyDevice& D)
{
	auto Bind = [&](EJoyFn Fn, int32 A, bool bInvert)
	{
		FJoyAxisBinding& B = Axes[int32(Fn)];
		if (!B.IsBound() && D.bHasAxis[A])
		{
			B.Device = D.Name;
			B.Axis = A;
			B.bInvert = bInvert;
			UE_LOG(LogTemp, Log, TEXT("JOYSTICK %s bound to %s %s"), FnName(Fn), *D.Name, AxisName(A));
		}
	};
	const FString Lower = D.Name.ToLower();
	if (Lower.Contains(TEXT("pedal")) || Lower.Contains(TEXT("rudder")))
	{
		Bind(EJoyFn::Yaw, D.bHasAxis[5] ? 5 : 2, false);
		if (D.bHasAxis[5])
		{
			Bind(EJoyFn::BrakeLeft, 0, false);
			Bind(EJoyFn::BrakeRight, 1, false);
		}
		return;
	}
	if (Lower.Contains(TEXT("throttle")) || Lower.Contains(TEXT("quadrant")))
	{
		for (int32 A = 0; A < FJoyDevice::MaxAxes; ++A)
		{
			if (D.bHasAxis[A])
			{
				Bind(EJoyFn::Throttle, A, true);
				return;
			}
		}
		return;
	}
	if (D.bHasAxis[0] && D.bHasAxis[1])
	{
		Bind(EJoyFn::Roll, 0, false);
		Bind(EJoyFn::Pitch, 1, true);
		Bind(EJoyFn::Yaw, 5, false);
		Bind(EJoyFn::Throttle, D.bHasAxis[2] ? 2 : 6, true);
	}
}

const TCHAR* FFlightJoystick::AxisName(int32 Axis)
{
	static const TCHAR* Names[] = { TEXT("X"), TEXT("Y"), TEXT("Z"), TEXT("Rx"), TEXT("Ry"), TEXT("Rz (twist)"), TEXT("slider"), TEXT("dial") };
	return Axis >= 0 && Axis < FJoyDevice::MaxAxes ? Names[Axis] : TEXT("none");
}

const TCHAR* FFlightJoystick::FnName(EJoyFn Fn)
{
	static const TCHAR* Names[] = { TEXT("Pitch"), TEXT("Roll"), TEXT("Rudder"), TEXT("Throttle"), TEXT("Left brake"), TEXT("Right brake") };
	return Fn < EJoyFn::Count ? Names[int32(Fn)] : TEXT("");
}

const TCHAR* FFlightJoystick::ButtonFnName(EJoyButtonFn Fn)
{
	static const TCHAR* Names[] = { TEXT("Gear"), TEXT("Flaps up"), TEXT("Flaps down"), TEXT("Speedbrake"), TEXT("Brakes"), TEXT("AP disconnect") };
	return Fn < EJoyButtonFn::Count ? Names[int32(Fn)] : TEXT("");
}

namespace
{
	FString ControlsFile() { return FPaths::ProjectSavedDir() / TEXT("Controls.json"); }
}

void FFlightJoystick::Save() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> AxisList, ButtonList, KnownList;
	for (int32 K = 0; K < int32(EJoyFn::Count); ++K)
	{
		const FJoyAxisBinding& B = Axes[K];
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("function"), FnName(EJoyFn(K)));
		O->SetStringField(TEXT("device"), B.Device);
		O->SetNumberField(TEXT("axis"), B.Axis);
		O->SetBoolField(TEXT("invert"), B.bInvert);
		O->SetNumberField(TEXT("deadzone"), B.Deadzone);
		O->SetNumberField(TEXT("curve"), B.Curve);
		AxisList.Add(MakeShared<FJsonValueObject>(O));
	}
	for (int32 K = 0; K < int32(EJoyButtonFn::Count); ++K)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("function"), ButtonFnName(EJoyButtonFn(K)));
		O->SetStringField(TEXT("device"), ButtonBindings[K].Device);
		O->SetNumberField(TEXT("button"), ButtonBindings[K].Button);
		ButtonList.Add(MakeShared<FJsonValueObject>(O));
	}
	for (const FString& N : Known)
	{
		KnownList.Add(MakeShared<FJsonValueString>(N));
	}
	Root->SetArrayField(TEXT("axes"), AxisList);
	Root->SetArrayField(TEXT("buttons"), ButtonList);
	Root->SetArrayField(TEXT("devices"), KnownList);
	FString Json;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json));
	if (!bFake)
	{
		FFileHelper::SaveStringToFile(Json, *ControlsFile());
	}
}

void FFlightJoystick::Load()
{
	FString Json;
	TSharedPtr<FJsonObject> Root;
	if (bFake || !FFileHelper::LoadFileToString(Json, *ControlsFile()) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root)
	{
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>* List;
	if (Root->TryGetArrayField(TEXT("axes"), List))
	{
		for (int32 K = 0; K < List->Num() && K < int32(EJoyFn::Count); ++K)
		{
			const TSharedPtr<FJsonObject> O = (*List)[K]->AsObject();
			FJoyAxisBinding& B = Axes[K];
			O->TryGetStringField(TEXT("device"), B.Device);
			O->TryGetNumberField(TEXT("axis"), B.Axis);
			O->TryGetBoolField(TEXT("invert"), B.bInvert);
			O->TryGetNumberField(TEXT("deadzone"), B.Deadzone);
			O->TryGetNumberField(TEXT("curve"), B.Curve);
		}
	}
	if (Root->TryGetArrayField(TEXT("buttons"), List))
	{
		for (int32 K = 0; K < List->Num() && K < int32(EJoyButtonFn::Count); ++K)
		{
			const TSharedPtr<FJsonObject> O = (*List)[K]->AsObject();
			O->TryGetStringField(TEXT("device"), ButtonBindings[K].Device);
			O->TryGetNumberField(TEXT("button"), ButtonBindings[K].Button);
		}
	}
	TArray<FString> Names;
	if (Root->TryGetStringArrayField(TEXT("devices"), Names))
	{
		Known.Append(Names);
	}
}
