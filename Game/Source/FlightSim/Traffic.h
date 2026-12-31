#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Traffic.generated.h"

class USkeletalMeshComponent;
class UAnimSequence;
struct FAirport;

/** One radio call from the traffic, for the HUD's ATC box: the station or callsign talking, the text, the words to speak and the voice. */
struct FTrafficCall
{
	FString Station, Text, Spoken, Voice;
};

/** Where an AI aircraft is, for the map and for ATC. */
struct FTrafficInfo
{
	FString Callsign;
	double Lat = 0, Lon = 0, AltitudeFt = 0, HeadingDeg = 0, SpeedKts = 0;
	bool bOnGround = true;
};

/**
 * AI airliners at the departure airport, flown along scripted paths instead of by JSBSim, so they
 * cost little. Departures wait at a free gate, push back, taxi along OpenStreetMap's taxiways to the
 * runway, hold short until it is clear, take off and climb out. Arrivals start 8 nm out on a 3 degree
 * final, flare, roll out, and taxi to a free gate, where they stay for a few minutes. They use the
 * runway parallel to the player's departure runway when there is one. Taxiing aircraft stop for
 * anyone close ahead of them, the player included. Ground and tower talk to them on the radio.
 * -NoTraffic turns it off and -NoTrafficRadio keeps their calls off the radio.
 */
UCLASS()
class FLIGHTSIM_API ATrafficActor : public AActor
{
	GENERATED_BODY()

public:
	ATrafficActor();
	virtual void Tick(float DeltaSeconds) override;

	/** Every AI aircraft that exists now. */
	TArray<FTrafficInfo> GetTraffic() const;
	/** Radio calls made since the last time this was called. */
	TArray<FTrafficCall> TakeCalls();
	/** The runway the traffic uses, as "28R", and whether an AI aircraft is on it or on short final. */
	FString GetRunwayIdent() const { return RunwayIdent; }
	const FString& GetIcao() const { return Icao; }
	bool IsRunwayBusy() const;
	/** The light level (400 by day, 2.5 at night): the lights' glow and whether the cabin windows show. */
	void SetLightBrightness(double Brightness);
	/** The AI aircraft on final or rolling out on the player's departure runway end, if any, for "traffic landing" calls. */
	FString TrafficLandingOn(const FString& Ident) const;

private:
	/** A polyline in metres east and north of the airport's reference point. */
	struct FPath
	{
		TArray<FVector2D> P;
		TArray<double> Cum;
		void Add(const FVector2D& X);
		double Length() const { return Cum.IsEmpty() ? 0.0 : Cum.Last(); }
		FVector2D At(double S) const;
		/** The heading change in degrees between S and S + Ahead. */
		double TurnAhead(double S, double Ahead) const;
	};
	enum class EPhase : uint8 { AtGate, Pushback, StartUp, TaxiOut, HoldShort, LineUp, TakeoffRoll, Climb, Final, Rollout, TaxiIn, Parked };
	struct FPlane
	{
		TObjectPtr<USkeletalMeshComponent> Mesh;
		FString Callsign, Spoken, Voice;
		EPhase Phase = EPhase::AtGate;
		FPath Path;
		double S = 0, Speed = 0, Alt = 0, Vs = 0, Pitch = 0, Roll = 0, Timer = 0, Gear = 0, LastHeading = 0;
		double Blocked = 0, IgnoreBlockUntil = 0;
		int32 Stand = -1;
		bool bReverse = false, bCalled = false, bCalled2 = false;
		/** Its type, and the speeds that go with it (m/s): rotation and final approach. */
		const struct FAircraftType* Type = nullptr;
		double Vr = 80, Vapp = 80;
		TObjectPtr<UAnimSequence> GearClip;
		/** The pushback tug, from a few seconds before pushback until it drives off after it. */
		TObjectPtr<class UProceduralMeshComponent> Tug;
		double TugAway = 0;
		/** Ground handling at the gate has finished (the bridge is pulling back). */
		bool bServiceEnded = false;
		/** A light aircraft doing a touch and go instead of a full stop. */
		bool bTouchAndGo = false;
		FVector2D Pos = FVector2D::ZeroVector;
		double Heading = 0;   // true, degrees
		/** Its lights: nav left, right, tail, strobes left, right, tail, beacons top, bottom (the type's Lights order), and the lit cabin windows. */
		TArray<TObjectPtr<class UStaticMeshComponent>> Lights;
		TObjectPtr<class UInstancedStaticMeshComponent> Windows;
		double LightPhase = 0;
	};
	TArray<FPlane> Planes;

	bool SetUp();
	/** A departure at a free gate; with bTaxiing, already on its way and 300 m from holding short. */
	void SpawnDeparture(bool bTaxiing = false);
	/** The taxi path from a point to the holding position of the runway, with the taxiways' names. */
	bool PlanTaxiOut(const FVector2D& From, FPath& Out, FString& Via) const;
	void CallTaxiOut(const FPlane& Pl, const FString& Via);
	void SpawnArrival();
	void Step(FPlane& Pl, double Dt);
	void Place(FPlane& Pl);
	/** Stops a taxiing aircraft that has anyone within 75 m ahead; true if it must wait. */
	bool IsBlocked(const FPlane& Pl) const;
	int32 PickFreeStand() const;
	bool PlanTaxi(const FVector2D& From, const FVector2D& To, FPath& Out, FString& Via) const;
	/** A new aircraft of this type, with a made-up airline callsign (or an N-number for a light aircraft). */
	FPlane* NewPlane(const struct FAircraftType& Type);
	/** A type for a stand: one that fits it, picked at random. */
	const struct FAircraftType& TypeFor(int32 Stand);
	/** Whether an aircraft of this type at the stand is clear of the parked ones, the player and other traffic. */
	bool HasRoom(int32 Stand, const struct FAircraftType& Type) const;
	class AAirportActor* FindAirportActor() const;
	void Radio(const FString& Station, const FString& Text, const FString& Spoken, const FString& Voice = TEXT("Samantha"));
	FVector2D Local(double Lat, double Lon) const;
	/** Along and across the AI runway from end RunwayEnd, in metres. */
	double AlongRunway(const FVector2D& X) const { return FVector2D::DotProduct(X - Thr, RwyDir); }
	double AcrossRunway(const FVector2D& X) const { return FVector2D::CrossProduct(RwyDir, X - Thr); }

	const FAirport* Airport = nullptr;
	FString Icao, RunwayIdent;
	FVector2D Thr = FVector2D::ZeroVector, RwyDir = FVector2D(0, 1);
	double RwyLength = 0, RwyHeight = 0, HoldM = 76;
	bool bReady = false, bRadio = true;
	double Clock = 0, NextDeparture = 100, NextArrival = 50;
	bool bFirst = true;
	int32 Serial = 0;
	int32 ForcedStand = -1;   // -TrafficGate=: the stand the first gate departure uses
	double NextStatus = 30;
	FRandomStream Rng;
	TArray<FTrafficCall> Calls;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequence>> GearClips;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> Meshes;
	/** The lights' materials (red, green, white, strobe) and the cabin windows'. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UMaterialInstanceDynamic>> LightMats;
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> WindowMat;
	double LightLevel = 400, LightClock = 0;
	void AddLights(FPlane& Pl);
	void UpdateLights(FPlane& Pl);
	void RemoveLights(FPlane& Pl);
};
