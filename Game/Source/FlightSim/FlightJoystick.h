#pragma once

#include "CoreMinimal.h"

/** One USB flight stick, throttle quadrant or set of pedals: its axes (-1 to 1) and buttons. */
struct FJoyDevice
{
	FString Name;
	static constexpr int32 MaxAxes = 8;   // X, Y, Z, Rx, Ry, Rz, slider, dial
	float Axes[MaxAxes] = {};
	bool bHasAxis[MaxAxes] = {};
	uint32 Buttons = 0;                    // the first 32 buttons, bit per button
};

/** What an axis can fly. */
enum class EJoyFn : uint8 { Pitch, Roll, Yaw, Throttle, BrakeLeft, BrakeRight, Count };
/** What a button can do. */
enum class EJoyButtonFn : uint8 { Gear, FlapsUp, FlapsDown, Speedbrake, Brakes, ApDisconnect, Count };

struct FJoyAxisBinding
{
	FString Device;
	int32 Axis = -1;
	bool bInvert = false;
	float Deadzone = 0.05f;
	float Curve = 1.0f;   // 1 straight; above 1 softer near the centre (or near idle, for levers)
	bool IsBound() const { return Axis >= 0; }
};

struct FJoyButtonBinding
{
	FString Device;
	int32 Button = -1;
	bool IsBound() const { return Button >= 0; }
};

/**
 * Flight sticks, throttles and rudder pedals. Unreal on a Mac only sees game controllers (Xbox,
 * PlayStation and the like), so this reads every HID joystick and multi-axis controller through
 * IOKit on a thread of its own. Each flight control and a few buttons can be bound to any axis or
 * button of any device, with invert, deadzone and a response curve, saved in Saved/Controls.json.
 * A device with no saved bindings is bound the usual way when it first appears: X roll, Y pitch,
 * the twist rudder and Z or the slider the throttle (pedals: twist rudder, X and Y toe brakes).
 * -FakeJoystick adds a stick whose axes sweep slowly, for testing without one.
 */
class FLIGHTSIM_API FFlightJoystick
{
public:
	static FFlightJoystick& Get();
	void Start();
	void Stop();

	/** Every connected device as it is now. */
	TArray<FJoyDevice> Devices() const;

	/**
	 * A control's value from its binding: pitch, roll and yaw -1 to 1 (elevator nose down, right
	 * roll, right rudder) and the throttle and brakes 0 to 1. False if unbound or not connected.
	 */
	bool Value(EJoyFn Fn, float& Out) const;
	bool IsButtonDown(EJoyButtonFn Fn) const;
	/** A -1 to 1 input through a deadzone and a curve (used for the gamepad sticks too). */
	static float Shape(float V, float Deadzone, float Curve);

	FJoyAxisBinding& Axis(EJoyFn Fn) { return Axes[int32(Fn)]; }
	FJoyButtonBinding& Button(EJoyButtonFn Fn) { return ButtonBindings[int32(Fn)]; }
	void Save() const;
	/** Binds the next axis that moves well away from where it is now (or button pressed); Update finishes it. */
	void Learn(EJoyFn Fn);
	void LearnButton(EJoyButtonFn Fn);
	bool IsLearning() const { return LearnFn != EJoyFn::Count || LearnButtonFn != EJoyButtonFn::Count; }
	bool IsLearning(EJoyFn Fn) const { return LearnFn == Fn; }
	bool IsLearning(EJoyButtonFn Fn) const { return LearnButtonFn == Fn; }
	/** Called each frame: finishes learning and binds new devices that have no bindings. */
	void Update();

	static const TCHAR* AxisName(int32 Axis);
	static const TCHAR* FnName(EJoyFn Fn);
	static const TCHAR* ButtonFnName(EJoyButtonFn Fn);

private:
	void Load();
	void AutoBind(const FJoyDevice& D);
	const FJoyDevice* Find(const TArray<FJoyDevice>& Now, const FString& Name) const;

	FJoyAxisBinding Axes[int32(EJoyFn::Count)];
	FJoyButtonBinding ButtonBindings[int32(EJoyButtonFn::Count)];
	TSet<FString> Known;   // devices the saved bindings already cover, or that were bound once
	EJoyFn LearnFn = EJoyFn::Count;
	EJoyButtonFn LearnButtonFn = EJoyButtonFn::Count;
	TArray<FJoyDevice> LearnFrom;
	double LearnUntil = 0;
	bool bFake = false;
	bool bStarted = false;
	struct FHid;
	TSharedPtr<FHid> Hid;
};
