#include "FlightSound.h"

#include "Misc/FileHelper.h"

namespace
{
	constexpr double TwoPi = 2.0 * UE_DOUBLE_PI;

	/** A one-pole low-pass step with cutoff Hz. */
	inline float OnePole(float& State, float In, float Hz, float Rate)
	{
		const float A = 1.0f - FMath::Exp(-2.0f * UE_PI * Hz / Rate);
		State += A * (In - State);
		return State;
	}
	inline float Approach(float From, float To, float PerSample)
	{
		return From + (To - From) * PerSample;
	}
}

float FFlightSynth::Noise()
{
	// xorshift32, white noise in -1..1.
	Seed ^= Seed << 13;
	Seed ^= Seed >> 17;
	Seed ^= Seed << 5;
	return float(Seed) / 2147483648.0f - 1.0f;
}

void FFlightSynth::Thump(float SinkFpm)
{
	ThumpAmp = FMath::Clamp(0.25f + SinkFpm / 700.0f, 0.25f, 1.4f);
	ThumpPhase = 0;
}

void FFlightSynth::Render(float* Out, int32 Frames, int32 Channels)
{
	const float Rate = SampleRate;
	// Parameters glide to their targets over about 0.1 s, so steps in the sim don't click.
	const float Glide = 1.0f - FMath::Exp(-1.0f / (0.1f * Rate));
	const float ThumpDecay = FMath::Exp(-1.0f / (0.22f * Rate));
	for (int32 F = 0; F < Frames; ++F)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			Now.N1[E] = Approach(Now.N1[E], Target.N1[E], Glide);
		}
		Now.Reverse = Approach(Now.Reverse, Target.Reverse, Glide);
		Now.IasKts = Approach(Now.IasKts, Target.IasKts, Glide);
		Now.GroundSpeedKts = Approach(Now.GroundSpeedKts, Target.bOnGround ? Target.GroundSpeedKts : 0.0f, Glide);
		Now.GearMoving = Approach(Now.GearMoving, Target.GearMoving, Glide);
		Now.FlapsMoving = Approach(Now.FlapsMoving, Target.FlapsMoving, Glide);
		Now.Volume = Approach(Now.Volume, Target.Volume, Glide);

		float L = 0.0f, R = 0.0f;
		const double ShaftHzAt100 = Target.FanRpmAt100 / 60.0;
		const int32 FanBlades = Target.FanBlades;
		if (Target.bPiston)
		{
			// A four-cylinder piston engine fires twice a revolution, as often as the two-blade
			// propeller passes: a pulse train of exhaust beats with the propeller's tone over it.
			const float N = FMath::Clamp(Now.N1[0] / 100.0f, 0.0f, 1.1f);
			if (N > 0.01f)
			{
				const double Fire = ShaftHzAt100 * N * 2.0;
				ShaftPhase[0] = FMath::Fmod(ShaftPhase[0] + TwoPi * Fire / Rate, TwoPi);
				float Pulse = 0.0f;
				for (int32 H = 1; H <= 12; ++H)
				{
					Pulse += float(FMath::Sin(H * ShaftPhase[0] + H * 0.9)) / float(H);
				}
				// Uneven firing: half-rate wobble, the way a flat four burbles.
				Pulse *= 1.0f + 0.25f * float(FMath::Sin(0.5 * ShaftPhase[0]));
				const float Exhaust = OnePole(RoarLp2[0], OnePole(RoarLp[0], Noise(), 400.0f + 900.0f * N, Rate), 400.0f + 900.0f * N, Rate);
				const float Engine = (0.10f + 0.30f * N) * Pulse * (0.6f + 0.8f * FMath::Abs(Exhaust)) + Exhaust * (0.2f + 0.9f * N * N);
				L += Engine * 0.5f;
				R += Engine * 0.5f;
			}
		}
		for (int32 E = 0; E < 2 && !Target.bPiston; ++E)
		{
			const float N = FMath::Clamp(Now.N1[E] / 100.0f, 0.0f, 1.15f);
			if (N < 0.01f)
			{
				continue;
			}
			const double Shaft = ShaftHzAt100 * N;
			FanPhase[E] = FMath::Fmod(FanPhase[E] + TwoPi * Shaft * FanBlades / Rate, TwoPi);
			ShaftPhase[E] = FMath::Fmod(ShaftPhase[E] + TwoPi * Shaft / Rate, TwoPi);
			WhinePhase[E] = FMath::Fmod(WhinePhase[E] + TwoPi * (2600.0 + 3800.0 * N) / Rate, TwoPi);
			// The fan's blade-passing tone and its second harmonic.
			float Engine = (0.05f + 0.16f * N * N) * (float(FMath::Sin(FanPhase[E])) + 0.35f * float(FMath::Sin(2.0 * FanPhase[E])));
			// Above about 85% the fan tips go supersonic and the shaft's own harmonics come through as a buzz-saw.
			const float Saw = FMath::Clamp((N - 0.85f) / 0.15f, 0.0f, 1.0f);
			if (Saw > 0.0f)
			{
				float Buzz = 0.0f;
				for (int32 H = 3; H <= 15; H += 2)
				{
					Buzz += float(FMath::Sin(H * ShaftPhase[E] + H * 1.7)) / float(H);
				}
				Engine += 0.10f * Saw * Buzz;
			}
			Engine += (0.012f + 0.03f * N) * float(FMath::Sin(WhinePhase[E]));
			// The roar: noise through two low-pass poles that open with thrust.
			const float Cut = 250.0f + 1600.0f * N;
			const float Roar = OnePole(RoarLp2[E], OnePole(RoarLp[E], Noise(), Cut, Rate), Cut, Rate);
			Engine += Roar * (0.15f + 2.4f * N * N * N) * (1.0f + 0.8f * Now.Reverse);
			// The left engine sits a little to the left.
			L += Engine * (E == 0 ? 0.62f : 0.38f);
			R += Engine * (E == 0 ? 0.38f : 0.62f);
		}

		// Wind: band-limited noise, louder and brighter with speed.
		const float Ias = FMath::Max(Now.IasKts, 0.0f);
		const float WindAmp = FMath::Square(Ias / 300.0f) * 0.9f;
		float Wind = 0.0f;
		if (WindAmp > 0.0005f)
		{
			const float Lp = OnePole(WindLp, Noise(), 300.0f + 9.0f * Ias, Rate);
			Wind = (Lp - OnePole(WindHp, Lp, 120.0f, Rate)) * WindAmp;
		}
		// The wheels on the pavement: a low rumble with occasional bumps.
		float Rumble = 0.0f;
		const float Gs = FMath::Max(Now.GroundSpeedKts, 0.0f);
		if (Gs > 0.5f)
		{
			const float Bump = OnePole(BumpLp, Noise() > 0.9993f ? 6.0f : 0.0f, 25.0f, Rate);
			Rumble = OnePole(RumbleLp2, OnePole(RumbleLp, Noise(), 110.0f, Rate), 110.0f, Rate) * FMath::Min(Gs / 140.0f, 1.0f) * (2.4f + Bump);
		}
		// Hydraulic motors of the gear and flaps.
		float Motor = 0.0f;
		if (Now.GearMoving + Now.FlapsMoving > 0.001f)
		{
			MotorPhase = FMath::Fmod(MotorPhase + TwoPi * 118.0 / Rate, TwoPi);
			Motor = (0.06f * Now.GearMoving + 0.035f * Now.FlapsMoving) * (float(FMath::Sin(MotorPhase)) + 0.3f * float(FMath::Sin(3.0 * MotorPhase)) + 0.2f * Noise());
		}
		// Touchdown.
		float Thud = 0.0f;
		if (ThumpAmp > 0.001f)
		{
			ThumpPhase += TwoPi * 52.0 / Rate;
			Thud = ThumpAmp * (float(FMath::Sin(ThumpPhase)) + 0.3f * Noise());
			ThumpAmp *= ThumpDecay;
		}

		// Stick shaker: an eccentric weight on the column at about 22 Hz, felt more than heard, so a
		// low rattle of filtered noise switched on and off by the weight's turn.
		float Warn = 0.0f;
		if (Target.bShaker)
		{
			ShakerPhase = FMath::Fmod(ShakerPhase + 22.0 / Rate, 1.0);
			const float Gate = ShakerPhase < 0.45 ? 1.0f : 0.0f;
			Warn += 1.6f * Gate * OnePole(ShakerLp, Noise(), 380.0f, Rate) + 0.25f * Gate * float(FMath::Sin(TwoPi * ShakerPhase * 3.0));
		}
		// Overspeed clacker: about eight sharp clicks a second.
		if (Target.bClacker)
		{
			ClackPhase += 8.0 / Rate;
			if (ClackPhase >= 1.0)
			{
				ClackPhase -= 1.0;
				ClackEnv = 1.0f;
			}
		}
		if (ClackEnv > 0.001f)
		{
			ClackTone = FMath::Fmod(ClackTone + 1750.0f / Rate, 1.0f);
			Warn += 0.5f * ClackEnv * (FMath::Sin(2.0f * UE_PI * ClackTone) + 0.6f * Noise());
			ClackEnv *= FMath::Exp(-1.0f / (0.012f * Rate));
		}
		const float Common = Wind + Rumble + Motor + Thud + Warn;
		const float Gain = 0.55f * Now.Volume;
		L = FMath::Tanh((L + Common) * Gain);
		R = FMath::Tanh((R + Common) * Gain);
		if (Channels == 1)
		{
			Out[F] = 0.5f * (L + R);
		}
		else
		{
			Out[F * Channels] = L;
			Out[F * Channels + 1] = R;
			for (int32 C = 2; C < Channels; ++C)
			{
				Out[F * Channels + C] = 0.0f;
			}
		}
	}
}

UFlightSoundComponent::UFlightSoundComponent(const FObjectInitializer& ObjectInitializer) : USynthComponent(ObjectInitializer)
{
	NumChannels = 2;
	bAllowSpatialization = false;
	bIsUISound = false;
}

bool UFlightSoundComponent::Init(int32& SampleRate)
{
	NumChannels = 2;
	Synth.SetSampleRate(float(SampleRate));
	return true;
}

int32 UFlightSoundComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	Synth.Render(OutAudio, NumSamples / NumChannels, NumChannels);
	return NumSamples;
}

void UFlightSoundComponent::Update(const FFlightSoundState& State)
{
	SynthCommand([this, State]() { Synth.SetState(State); });
}

void UFlightSoundComponent::Thump(float SinkFpm)
{
	SynthCommand([this, SinkFpm]() { Synth.Thump(SinkFpm); });
}

bool UFlightSoundComponent::RenderTest(const FString& Path)
{
	// Each step holds a state for some seconds: idle, take-off thrust rolling, climb, cruise,
	// gear down on the approach, and a 400 fpm touchdown with reversers.
	struct FStep { float Seconds, N1, Ias, Gs; bool bGround; float Gear, Rev; bool bThump; bool bShaker = false, bClacker = false; };
	const FStep Steps[] = {
		{ 3, 22, 0, 0, true, 0, 0, false },      // idle at the gate
		{ 4, 100, 120, 120, true, 0, 0, false }, // take-off roll
		{ 3, 98, 170, 0, false, 1, 0, false },   // climb, gear coming up
		{ 3, 85, 300, 0, false, 0, 0, false },   // cruise
		{ 3, 40, 145, 0, false, 1, 0, false },   // approach, gear going down
		{ 3, 70, 130, 130, true, 0, 1, true },   // touchdown and reversers
		{ 2, 60, 120, 0, false, 0, 0, false, true, false },   // stick shaker
		{ 2, 85, 340, 0, false, 0, 0, false, false, true },   // overspeed clacker
	};
	constexpr int32 Rate = 48000;
	FFlightSynth Synth;
	Synth.SetSampleRate(Rate);
	TArray<float> Samples;
	for (const FStep& St : Steps)
	{
		FFlightSoundState S;
		S.N1[0] = S.N1[1] = St.N1;
		S.IasKts = St.Ias;
		S.GroundSpeedKts = St.Gs;
		S.bOnGround = St.bGround;
		S.GearMoving = St.Gear;
		S.Reverse = St.Rev;
		S.bShaker = St.bShaker;
		S.bClacker = St.bClacker;
		Synth.SetState(S);
		if (St.bThump)
		{
			Synth.Thump(400.0f);
		}
		const int32 Frames = int32(St.Seconds * Rate);
		const int32 At = Samples.AddUninitialized(Frames * 2);
		Synth.Render(&Samples[At], Frames, 2);
	}
	// 16-bit stereo PCM WAV.
	TArray<uint8> Wav;
	auto U32 = [&](uint32 V) { for (int32 K = 0; K < 4; ++K) Wav.Add(uint8(V >> (8 * K))); };
	auto U16 = [&](uint16 V) { Wav.Add(uint8(V)); Wav.Add(uint8(V >> 8)); };
	auto Tag = [&](const char* T) { for (int32 K = 0; K < 4; ++K) Wav.Add(uint8(T[K])); };
	const uint32 DataBytes = uint32(Samples.Num() * 2);
	Tag("RIFF"); U32(36 + DataBytes); Tag("WAVE");
	Tag("fmt "); U32(16); U16(1); U16(2); U32(Rate); U32(Rate * 4); U16(4); U16(16);
	Tag("data"); U32(DataBytes);
	for (const float V : Samples)
	{
		U16(uint16(int16(FMath::Clamp(V, -1.0f, 1.0f) * 32767.0f)));
	}
	return FFileHelper::SaveArrayToFile(Wav, *Path);
}
