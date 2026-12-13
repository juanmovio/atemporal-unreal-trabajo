#include "ATMReloj.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogATMReloj, Log, All);

// Ejes locales del reloj: X sale de la pared hacia la sala, Z arriba. Mirandolo de frente, la derecha es -Y.
static FVector EnEsfera(float AnguloHorario, float R)   // angulo en grados desde las 12, en sentido horario
{
	const float A = FMath::DegreesToRadians(AnguloHorario);
	return FVector(0.f, -FMath::Sin(A) * R, FMath::Cos(A) * R);
}

FVector UATMInteractivoReloj::PuntoObjetivo() const
{
	if (const AATMReloj* R = Cast<AATMReloj>(GetOwner())) return R->CentroEsfera();
	return Super::PuntoObjetivo();
}

AATMReloj::AATMReloj()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cil(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cub(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MB(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	MallaCilindro = Cil.Object; MallaCubo = Cub.Object; MatBase = MB.Object;

	Raiz = CreateDefaultSubobject<USceneComponent>(TEXT("Raiz"));
	RootComponent = Raiz;
	Raiz->SetMobility(EComponentMobility::Movable);

	const float D = Diametro, P = Profundidad;
	const float Lip = 0.9f;                       // borde delantero: la esfera queda hundida
	const float RDial = D * 0.5f - 1.3f;
	const float XDial = P - Lip;                  // frente de la esfera

	// caja (cuerpo)
	Caja = Pieza(TEXT("Caja"), MallaCilindro, Raiz, 0);
	const float Cuerpo = P - Lip - 0.35f;        // el frente del cuerpo queda detras de la esfera (sin parpadeo entre caras)
	Caja->SetRelativeLocation(FVector(Cuerpo * 0.5f, 0.f, 0.f));
	Caja->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	Caja->SetRelativeScale3D(FVector(D / 100.f, D / 100.f, Cuerpo / 100.f));
	// aro delantero (segmentos finos alrededor)
	{
		const float RAro = D * 0.5f - 0.65f;
		const float Largo = 2.f * PI * RAro / SegmentosAro * 1.08f;
		for (int32 i = 0; i < SegmentosAro; ++i)
		{
			const float Ang = 360.f * i / SegmentosAro;
			UStaticMeshComponent* M = Pieza(*FString::Printf(TEXT("Aro_%02d"), i), MallaCubo, Raiz, 0);
			M->SetRelativeLocation(FVector(P - Lip * 0.5f, 0.f, 0.f) + EnEsfera(Ang, RAro));
			M->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector::ForwardVector, EnEsfera(Ang, 1.f)).Rotator());
			M->SetRelativeScale3D(FVector(Lip / 100.f, Largo / 100.f, 1.3f / 100.f));
		}
	}
	// esfera
	{
		UStaticMeshComponent* M = Pieza(TEXT("Esfera"), MallaCilindro, Raiz, 1);
		M->SetRelativeLocation(FVector(XDial - 0.15f, 0.f, 0.f));
		M->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
		M->SetRelativeScale3D(FVector(RDial * 2.f / 100.f, RDial * 2.f / 100.f, 0.3f / 100.f));
	}
	// marcas de minutos y de horas
	for (int32 i = 0; i < 60; ++i)
	{
		const bool bHora = (i % 5) == 0;
		const float Len = bHora ? 1.7f : 0.65f, W = bHora ? 0.55f : 0.22f;
		UStaticMeshComponent* M = Pieza(*FString::Printf(TEXT("Marca_%02d"), i), MallaCubo, Raiz, 2);
		M->SetRelativeLocation(FVector(XDial + 0.05f, 0.f, 0.f) + EnEsfera(i * 6.f, RDial - 0.6f - Len * 0.5f));
		M->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector::ForwardVector, EnEsfera(i * 6.f, 1.f)).Rotator());
		M->SetRelativeScale3D(FVector(0.1f / 100.f, W / 100.f, Len / 100.f));
		M->SetCastShadow(false);
	}
	// numeros
	for (int32 h = 1; h <= 12; ++h)
	{
		UTextRenderComponent* T = CreateDefaultSubobject<UTextRenderComponent>(*FString::Printf(TEXT("Numero_%02d"), h));
		T->SetupAttachment(Raiz);
		T->SetText(FText::AsNumber(h));
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(3.1f);
		T->SetTextRenderColor(FColor(14, 14, 15));
		T->SetRelativeLocation(FVector(XDial + 0.08f, 0.f, 0.f) + EnEsfera(h * 30.f, RDial - 4.3f));
		T->SetCastShadow(false);
		T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		T->SetMobility(EComponentMobility::Movable);
		Numeros.Add(T);
	}
	// agujas (pivote en el centro; la aguja apunta a +Z del pivote)
	auto Aguja = [&](const TCHAR* Nombre, float X, float Largo, float Cola, float Ancho, TObjectPtr<USceneComponent>& Pivote)
	{
		Pivote = CreateDefaultSubobject<USceneComponent>(*FString::Printf(TEXT("Pivote_%s"), Nombre));
		Pivote->SetupAttachment(Raiz);
		Pivote->SetMobility(EComponentMobility::Movable);
		Pivote->SetRelativeLocation(FVector(X, 0.f, 0.f));
		UStaticMeshComponent* M = Pieza(*FString::Printf(TEXT("Aguja_%s"), Nombre), MallaCubo, Pivote, 2);
		M->SetRelativeLocation(FVector(0.f, 0.f, (Largo - Cola) * 0.5f));
		M->SetRelativeScale3D(FVector(0.12f / 100.f, Ancho / 100.f, (Largo + Cola) / 100.f));
	};
	Aguja(TEXT("Hora"), XDial + 0.25f, RDial * 0.52f, 1.4f, 0.95f, PivoteHora);
	Aguja(TEXT("Minuto"), XDial + 0.42f, RDial * 0.80f, 1.8f, 0.62f, PivoteMinuto);
	Aguja(TEXT("Segundo"), XDial + 0.6f, RDial * 0.86f, 3.0f, 0.24f, PivoteSegundo);
	{
		UStaticMeshComponent* M = Pieza(TEXT("Centro"), MallaCilindro, Raiz, 2);
		M->SetRelativeLocation(FVector(XDial + 0.7f, 0.f, 0.f));
		M->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
		M->SetRelativeScale3D(FVector(1.1f / 100.f, 1.1f / 100.f, 0.35f / 100.f));
	}

	Interactivo = CreateDefaultSubobject<UATMInteractivoReloj>(TEXT("Interactivo"));
	Interactivo->Datos.Accion = EATMAccion::Observar;
	Interactivo->Datos.Texto = FText::FromString(TEXT("MIRAR RELOJ"));
	Interactivo->Datos.Distancia = 560.f;
	Interactivo->Datos.Radio = 20.f;
	Interactivo->Datos.FovZoom = 16.f;          // esta a ~4 m de la silla: asi se leen bien numeros y agujas
	Interactivo->Datos.bResaltar = false;       // es un reloj real: sin brillo
}

UStaticMeshComponent* AATMReloj::Pieza(const FName& Nombre, UStaticMesh* Malla, USceneComponent* Padre, int32 Grupo)
{
	UStaticMeshComponent* M = CreateDefaultSubobject<UStaticMeshComponent>(Nombre);
	M->SetupAttachment(Padre);
	M->SetStaticMesh(Malla);
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetGenerateOverlapEvents(false);
	M->SetMobility(EComponentMobility::Movable);
	M->bReceivesDecals = false;
	Piezas.Add(M); GrupoPieza.Add(Grupo);
	return M;
}

FVector AATMReloj::CentroEsfera() const
{
	return GetActorTransform().TransformPosition(FVector(Profundidad - 0.9f, 0.f, 0.f));
}

UMaterialInstanceDynamic* AATMReloj::Mat(const FLinearColor& C, float Rugosidad)
{
	if (!MatBase) return nullptr;
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(MatBase, this);
	M->SetVectorParameterValue(TEXT("Color"), C);
	Mats.Add(M);
	return M;
}

void AATMReloj::Pintar()
{
	Mats.Reset();
	UMaterialInstanceDynamic* MC = Mat(ColorCaja, 0.4f);
	UMaterialInstanceDynamic* ME = Mat(ColorEsfera, 0.7f);
	UMaterialInstanceDynamic* MA = Mat(ColorAgujas, 0.5f);
	for (int32 i = 0; i < Piezas.Num(); ++i)
		if (Piezas[i] && GrupoPieza.IsValidIndex(i)) Piezas[i]->SetMaterial(0, GrupoPieza[i] == 0 ? MC : GrupoPieza[i] == 1 ? ME : MA);
}

void AATMReloj::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Pintar();
	PonerHora(FDateTime::Now().GetTimeOfDay().GetTotalSeconds() + 0.5, 1.f);
}

void AATMReloj::BeginPlay()
{
	Super::BeginPlay();
	Pintar();
	Base = bHoraReal ? FDateTime::Now().GetTimeOfDay().GetTotalSeconds() : HoraInicial.GetTotalSeconds();
	TReal0 = FPlatformTime::Seconds();
	Atenuacion = NewObject<USoundAttenuation>(this);
	Atenuacion->Attenuation.bAttenuate = true;
	Atenuacion->Attenuation.bSpatialize = true;
	Atenuacion->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
	Atenuacion->Attenuation.AttenuationShapeExtents = FVector(60.f, 0.f, 0.f);
	Atenuacion->Attenuation.FalloffDistance = RadioSonido;
	UE_LOG(LogATMReloj, Display, TEXT("ATM reloj en marcha: %02d:%02d:%02d (%s)"), int32(Base / 3600.0) % 24, int32(Base / 60.0) % 60, int32(Base) % 60, *GetActorNameOrLabel());
}

void AATMReloj::PonerHora(double S, float /*F*/)
{
	// segundero de cuarzo: salta al empezar cada segundo y se asienta (pasa apenas y vuelve)
	auto Sv = [](float t) { t = FMath::Clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); };
	const double Entero = FMath::FloorToDouble(S);
	const float Frac = float(S - Entero);
	const float Paso = Frac >= 0.12f ? 1.f : (Frac < 0.06f ? Sv(Frac / 0.06f) * 1.035f : 1.035f - 0.035f * Sv((Frac - 0.06f) / 0.06f));
	const float ASeg = (float(FMath::Fmod(Entero - 1.0, 60.0)) + Paso) * 6.f;
	const float AMin = float(FMath::Fmod(S / 60.0, 60.0)) * 6.f;
	const float AHor = float(FMath::Fmod(S / 3600.0, 12.0)) * 30.f;
	auto Girar = [](USceneComponent* Pv, float Ang)
	{
		if (Pv) Pv->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector::ForwardVector, EnEsfera(Ang, 1.f)).Rotator());
	};
	Girar(PivoteSegundo, ASeg); Girar(PivoteMinuto, AMin); Girar(PivoteHora, AHor);
}

void AATMReloj::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double S = Base + (FPlatformTime::Seconds() - TReal0);
	PonerHora(S, 1.f);
	const int64 Seg = int64(FMath::FloorToDouble(S));
	if (Seg != UltimoSegundo)
	{
		const bool bPrimero = UltimoSegundo < 0;
		UltimoSegundo = Seg;
		if (!bPrimero && Tic.Num() > 0)
		{
			// mas presente solo mientras se lo mira de cerca (FOV chico)
			float Vol = VolumenTic;
			if (APlayerCameraManager* CM = UGameplayStatics::GetPlayerCameraManager(this, 0)) if (CM->GetFOVAngle() < 45.f) Vol = VolumenTicCerca;
			if (USoundBase* Snd = Tic[(TicAlterno++) % Tic.Num()])
				UGameplayStatics::PlaySoundAtLocation(this, Snd, CentroEsfera(), Vol, FMath::FRandRange(0.99f, 1.01f), 0.f, Atenuacion);
		}
	}
}
