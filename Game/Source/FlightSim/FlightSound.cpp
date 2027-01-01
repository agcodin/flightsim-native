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

void FFlightSynth::Thunder(float DistanceKm)
{
	ThunderWait = DistanceKm / 0.34f;
	ThunderHz = FMath::Clamp(420.0f / (1.0f + DistanceKm), 45.0f, 260.0f);
	ThunderFade = 1.6f + 0.35f * DistanceKm;
}

void FFlightSynth::Render(float* Out, int32 Frames, int32 Channels)
{
	const float Rate = SampleRate;
	// Parameters glide to their targets over about 0.1 s, so steps in the sim don't click.
	const float Glide = 1.0f - FMath::Exp(-1.0f / (0.1f * Rate));
	const float ThumpDecay = FMath::Exp(-1.0f / (0.22f * Rate));
	const float LightOffDecay = FMath::Exp(-1.0f / (3.5f * Rate));   // the start's roar fades over about 10 s, as in recordings of GE90 starts
	for (int32 F = 0; F < Frames; ++F)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			Now.N1[E] = Approach(Now.N1[E], Target.N1[E], Glide);
			Now.N2[E] = Approach(Now.N2[E], Target.N2[E], Glide);
			// The starter valve opens and closes over about half a second; the flame takes a second
			// or two to settle after light-off.
			StarterAmp[E] = Approach(StarterAmp[E], Target.bStarter[E] ? 1.0f : 0.0f, Glide * 0.2f);
			LitAmp[E] = Approach(LitAmp[E], Target.bLit[E] ? 1.0f : 0.0f, Glide * 0.06f);
			if (Target.bLit[E] && !bWasLit[E] && Now.N2[E] < 45.0f)
			{
				LightOff[E] = 1.0f;   // a start, not a sim that begins with the engines running
			}
			bWasLit[E] = Target.bLit[E];
			LightOff[E] *= LightOffDecay;
		}
		ApuAmp = Approach(ApuAmp, Target.bApu ? 1.0f : 0.0f, Glide * 0.02f);
		Now.Reverse = Approach(Now.Reverse, Target.Reverse, Glide);
		Now.IasKts = Approach(Now.IasKts, Target.IasKts, Glide);
		Now.GroundSpeedKts = Approach(Now.GroundSpeedKts, Target.bOnGround ? Target.GroundSpeedKts : 0.0f, Glide);
		Now.GearMoving = Approach(Now.GearMoving, Target.GearMoving, Glide);
		Now.FlapsMoving = Approach(Now.FlapsMoving, Target.FlapsMoving, Glide);
		Now.Volume = Approach(Now.Volume, Target.Volume, Glide);
		Now.Inside = Approach(Now.Inside, Target.Inside, Glide * 0.1f);
		const bool bRetune = (TuneTick++ & 15) == 0;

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
			const float C = FMath::Clamp(Now.N2[E] / 100.0f, 0.0f, 1.1f);
			if (N < 0.01f && C < 0.005f && StarterAmp[E] < 0.001f)
			{
				continue;
			}
			float Engine = 0.0f;
			// The air turbine starter: a small turbine geared to the core, spun by APU bleed air. Its
			// whine rises from about 1 kHz to 6 kHz as it brings the core up to cutout (near 50% N2),
			// over the hiss of the air in the duct.
			if (StarterAmp[E] > 0.001f)
			{
				const double StarterHz = 1000.0 + 5000.0 * FMath::Min(C / 0.5f, 1.0f);
				StarterPhase[E] = FMath::Fmod(StarterPhase[E] + TwoPi * StarterHz / Rate, TwoPi);
				const float Tone = float(FMath::Sin(StarterPhase[E])) + 0.45f * float(FMath::Sin(2.0 * StarterPhase[E])) + 0.2f * float(FMath::Sin(3.0 * StarterPhase[E]));
				const float Hiss = OnePole(HissLp[E], Noise(), 5000.0f, Rate);
				const float Duct = Hiss - OnePole(HissHp[E], Hiss, 1500.0f, Rate);
				Engine += StarterAmp[E] * ((0.006f + 0.012f * FMath::Min(C / 0.4f, 1.0f)) * Tone + 0.12f * Duct);
			}
			// The core: its compressor's first stage passing (38 blades at 155.5 Hz shaft speed at
			// 100% N2), the shaft's own hum, and once lit the rumble of the combustor.
			if (C > 0.005f)
			{
				const double CoreHz = 155.5 * C;
				WhinePhase[E] = FMath::Fmod(WhinePhase[E] + TwoPi * CoreHz * 38.0 / Rate, TwoPi);
				CoreShaftPhase[E] = FMath::Fmod(CoreShaftPhase[E] + TwoPi * CoreHz / Rate, TwoPi);
				Engine += (0.002f + 0.009f * C) * float(FMath::Sin(WhinePhase[E]));   // faint: 30-40 dB under the fan in recordings
				Engine += 0.03f * C * C * (float(FMath::Sin(CoreShaftPhase[E])) + 0.5f * float(FMath::Sin(2.0 * CoreShaftPhase[E])));
			}
			if (LitAmp[E] > 0.001f || LightOff[E] > 0.001f)
			{
				// The combustor's rumble, deep and heavy: most of a big turbofan's sound at idle is
				// below 150 Hz, a growl more felt than heard.
				const float Burn = OnePole(BurnLp2[E], OnePole(BurnLp[E], Noise(), 140.0f, Rate), 140.0f, Rate);
				Engine += Burn * LitAmp[E] * (0.5f + 1.5f * C);
				// Light-off: the fuel catches all round the combustor at once, a long low whump.
				const float Whump = OnePole(WhumpLp[E], Noise(), 120.0f, Rate);
				Engine += LightOff[E] * 5.0f * Whump;
			}
			if (N < 0.01f)
			{
				L += Engine * (E == 0 ? 0.62f : 0.38f);
				R += Engine * (E == 0 ? 0.38f : 0.62f);
				continue;
			}
			const double Shaft = ShaftHzAt100 * N;
			FanPhase[E] = FMath::Fmod(FanPhase[E] + TwoPi * Shaft * FanBlades / Rate, TwoPi);
			ShaftPhase[E] = FMath::Fmod(ShaftPhase[E] + TwoPi * Shaft / Rate, TwoPi);
			// The fan's blade-passing tone and its second harmonic, roughened by noise in a band
			// round it so it hums like a fan rather than whistling like an oscillator.
			// The GE90's moan: noise in a band a fifth of an octave wide round the blade-passing
			// frequency, and its second harmonic. In recordings of starts it is the loudest thing
			// there is, climbing from about 100 Hz to 240 Hz at idle; at take-off thrust (near 770 Hz)
			// it sits about 25 dB under the roar.
			const float FanBpf = float(Shaft * FanBlades);
			if (bRetune)
			{
				Moan[E].Tune(FanBpf, 4.5f, Rate);
				Moan2[E].Tune(2.0f * FanBpf, 6.0f, Rate);
			}
			const float MoanAmp = (11.0f + 6.0f * N) * FMath::Min(1.0f, N / 0.06f);
			Engine += MoanAmp * (Moan[E].Step(Noise()) + 0.4f * Moan2[E].Step(Noise()));
			Engine += (0.012f + 0.03f * N * N) * (float(FMath::Sin(FanPhase[E])) + 0.3f * float(FMath::Sin(2.0 * FanPhase[E])));
			// The GE90's deep rumble: noise under 70 Hz that grows with thrust, swelling and fading
			// slowly (the throb of air off a 3.25 m fan), so the engine has weight at idle too.
			const float Sub = OnePole(SubLp2[E], OnePole(SubLp[E], Noise(), 70.0f, Rate), 70.0f, Rate);
			const float Throb = 1.0f + 0.35f * OnePole(ThrobLp[E], Noise() * 40.0f, 1.5f, Rate);
			Engine += Sub * (1.3f + 6.0f * N) * Throb;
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
			// The roar: noise through two low-pass poles that open with thrust.
			const float Cut = 160.0f + 1500.0f * N;
			const float Roar = OnePole(RoarLp2[E], OnePole(RoarLp[E], Noise(), Cut, Rate), Cut, Rate);
			Engine += Roar * (0.15f + 2.4f * N * N * N) * (1.0f + 0.8f * Now.Reverse);
			// The left engine sits a little to the left.
			L += Engine * (E == 0 ? 0.62f : 0.38f);
			R += Engine * (E == 0 ? 0.38f : 0.62f);
		}

		// The APU in the tail: a turbine whine near 1.2 kHz and a low exhaust hum, faint up front.
		if (ApuAmp > 0.001f)
		{
			ApuPhase = FMath::Fmod(ApuPhase + TwoPi * 1180.0 / Rate, TwoPi);
			const float Hum = OnePole(ApuLp, Noise(), 160.0f, Rate);
			const float Apu = ApuAmp * (0.012f * float(FMath::Sin(ApuPhase)) + 0.25f * Hum);
			L += Apu * 0.5f;
			R += Apu * 0.5f;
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

		float Rolling = 0.0f;
		if (ThunderWait >= 0.0f && (ThunderWait -= 1.0f / Rate) < 0.0f)
		{
			ThunderAmp = FMath::Clamp(260.0f / ThunderHz * 1.4f, 1.2f, 6.0f) * FMath::Clamp(ThunderHz / 90.0f, 0.5f, 1.6f);
		}
		if (ThunderAmp > 0.002f)
		{
			const float Roll = 0.45f + 3.0f * FMath::Abs(OnePole(ThunderRoll, Noise() * 12.0f, 2.2f, Rate));
			Rolling = ThunderAmp * Roll * OnePole(ThunderLp2, OnePole(ThunderLp, Noise(), ThunderHz, Rate), ThunderHz, Rate);
			ThunderAmp *= FMath::Exp(-1.0f / (ThunderFade * Rate));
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
		// A low shelf on the engines: the cabin and the flight deck carry the low end of the engines
		// far better than the high, which the oscillators alone left thin.
		L += 0.8f * OnePole(ShelfL, L, 180.0f, Rate);
		R += 0.8f * OnePole(ShelfR, R, 180.0f, Rate);
		const float Common = Wind + Rumble + Motor + Thud + Warn + Rolling;
		const float Gain = 0.55f * Now.Volume;
		L += Common;
		R += Common;
		// Inside, the fuselage takes off most of what is above a few hundred hertz (in cabin
		// recordings of a GE90 take-off the band above 1 kHz is about 22 dB under the band below 150 Hz).
		if (Now.Inside > 0.001f)
		{
			const float Ml = OnePole(InLp[1], OnePole(InLp[0], L, 240.0f, Rate), 240.0f, Rate);
			const float Mr = OnePole(InLp[3], OnePole(InLp[2], R, 240.0f, Rate), 240.0f, Rate);
			L = FMath::Lerp(L, Ml * 1.25f, 0.96f * Now.Inside);
			R = FMath::Lerp(R, Mr * 1.25f, 0.96f * Now.Inside);
		}
		L = FMath::Tanh(L * Gain);
		R = FMath::Tanh(R * Gain);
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

void UFlightSoundComponent::Thunder(float DistanceKm)
{
	SynthCommand([this, DistanceKm]() { Synth.Thunder(DistanceKm); });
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
	// First a GE90 start from cold, one engine, a second at a time: APU on, starter in, the core
	// turning up, light-off at 22% N2, starter cutout at 50%, then idle (22% N1, 60% N2).
	{
		const float Core[] = { 0, 4, 9, 14, 18, 22, 26, 31, 36, 42, 48, 52, 56, 59, 60, 60 };
		const float Fan[] = { 0, 0, 1, 2, 3, 4, 6, 8, 11, 14, 17, 19, 21, 22, 22, 22 };
		for (int32 T = 0; T < UE_ARRAY_COUNT(Core); ++T)
		{
			FFlightSoundState S;
			S.bApu = true;
			S.N2[1] = Core[T];
			S.N1[1] = Fan[T];
			S.bStarter[1] = T >= 1 && Core[T] < 50.0f;
			S.bLit[1] = Core[T] >= 22.0f;
			Synth.SetState(S);
			const int32 At = Samples.AddUninitialized(Rate * 5);   // 2.5 s a step: light-off to idle in about 25 s
			Synth.Render(&Samples[At], Rate * 5 / 2, 2);
		}
	}
	for (const FStep& St : Steps)
	{
		FFlightSoundState S;
		S.N1[0] = S.N1[1] = St.N1;
		S.N2[0] = S.N2[1] = 60.0f + 0.4f * (St.N1 - 22.0f);   // about 60% at idle to 91% at full thrust
		S.bLit[0] = S.bLit[1] = true;
		S.IasKts = St.Ias;
		S.GroundSpeedKts = St.Gs;
		S.bOnGround = St.bGround;
		S.GearMoving = St.Gear;
		S.Reverse = St.Rev;
		S.bShaker = St.bShaker;
		S.bClacker = St.bClacker;
		S.Inside = 1.0f;   // the flight is heard from the cabin, like the recordings it is checked against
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
