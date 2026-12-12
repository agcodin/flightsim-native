#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "FlightSound.generated.h"

/** What the sound is made from, set by the aircraft every frame. */
struct FFlightSoundState
{
	float N1[2] = { 0.0f, 0.0f };   // percent
	float N2[2] = { 0.0f, 0.0f };   // percent, the core: its compressor whine and the start
	bool bStarter[2] = { false, false };   // the air turbine starter is turning the core
	bool bLit[2] = { false, false };       // burning fuel (after light-off)
	bool bApu = false;                     // the APU is running (heard faintly from the tail)
	float Reverse = 0.0f;           // 0 stowed, 1 deployed
	float IasKts = 0.0f;
	float GroundSpeedKts = 0.0f;
	bool bOnGround = true;
	float GearMoving = 0.0f;        // 0 to 1, how fast the gear is travelling
	float FlapsMoving = 0.0f;
	float Volume = 1.0f;            // 0 when paused
	bool bShaker = false;           // the stick shaker, with the stall warning
	bool bClacker = false;          // the overspeed clacker, above Vmo
	/** The engines: fan rpm at 100% N1 and blade count, or one piston engine and propeller. */
	float FanRpmAt100 = 2355.0f;
	int32 FanBlades = 22;
	bool bPiston = false;
};

/**
 * The aircraft's sound, made from noise and oscillators rather than recordings. A GE90 start: the
 * air turbine starter's rising whine and the hiss of bleed air in the duct, the core's compressor
 * whine climbing with N2 (38 first-stage blades at 9,332 rpm, so about 5.9 kHz at 100%), then at
 * light-off a low whump as the fuel catches and the combustion rumble that stays. Then each engine's fan
 * tone at its blade-passing frequency (the GE90's 22 blades, so about 190 Hz at idle and 860 Hz at
 * full thrust), the buzz-saw tones of the fan tips above 85% N1, the compressor whine, and the jet's
 * roar, louder with the reversers out; wind noise that rises with airspeed; the rumble of the
 * wheels on the runway; the hydraulic motors of the gear and flaps while they move; and a thump at
 * touchdown that is stronger the harder the landing. The stick shaker rattles with the stall warning
 * and the clacker clicks above the maximum operating speed. Plain C++ so a test can render it to a file.
 */
class FLIGHTSIM_API FFlightSynth
{
public:
	void SetSampleRate(float Rate) { SampleRate = Rate; }
	void SetState(const FFlightSoundState& In) { Target = In; }
	/** A touchdown at this sink rate (fpm). */
	void Thump(float SinkFpm);
	/** Fills Frames frames of interleaved audio with Channels channels (1 or 2). */
	void Render(float* Out, int32 Frames, int32 Channels);

private:
	float Noise();
	float SampleRate = 48000.0f;
	FFlightSoundState Target, Now;
	uint32 Seed = 22222;
	double FanPhase[2] = { 0, 0 }, ShaftPhase[2] = { 0, 0 }, WhinePhase[2] = { 0, 0 }, MotorPhase = 0, ThumpPhase = 0;
	double StarterPhase[2] = { 0, 0 }, CoreShaftPhase[2] = { 0, 0 }, ApuPhase = 0;
	float StarterAmp[2] = { 0, 0 }, LitAmp[2] = { 0, 0 }, LightOff[2] = { 0, 0 }, ApuAmp = 0;
	float HissLp[2] = { 0, 0 }, HissHp[2] = { 0, 0 }, BurnLp[2] = { 0, 0 }, BurnLp2[2] = { 0, 0 }, WhumpLp[2] = { 0, 0 }, ApuLp = 0;
	bool bWasLit[2] = { false, false };
	float RoarLp[2] = { 0, 0 }, RoarLp2[2] = { 0, 0 }, WindLp = 0, WindHp = 0, RumbleLp = 0, RumbleLp2 = 0, BumpLp = 0;
	float ThumpAmp = 0;
	float SubLp[2] = { 0, 0 }, SubLp2[2] = { 0, 0 }, ThrobLp[2] = { 0, 0 }, FanBandLp[2] = { 0, 0 }, FanBandHp[2] = { 0, 0 }, ShelfL = 0, ShelfR = 0;
	double ShakerPhase = 0, ClackPhase = 0;
	float ShakerLp = 0, ClackEnv = 0, ClackTone = 0;
};

/** Plays FFlightSynth through the audio mixer, in 2D (it is the sound inside the aircraft). */
UCLASS()
class FLIGHTSIM_API UFlightSoundComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UFlightSoundComponent(const FObjectInitializer& ObjectInitializer);
	/** Sends the state to the audio thread. */
	void Update(const FFlightSoundState& State);
	void Thump(float SinkFpm);

	/** Renders the synth through a scripted take-off, cruise and landing to a 16-bit WAV, for -SoundTest. */
	static bool RenderTest(const FString& Path);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	FFlightSynth Synth;   // touched only on the audio thread after Start
};
