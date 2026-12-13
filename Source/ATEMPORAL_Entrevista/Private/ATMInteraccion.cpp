#include "ATMInteraccion.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/FontFace.h"
#include "EngineUtils.h"
#include "Animation/SkeletalMeshActor.h"
#include "Fonts/CompositeFont.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "InputCoreTypes.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/CoreStyle.h"

DEFINE_LOG_CATEGORY_STATIC(LogATMInt, Log, All);

static float SuaveI(float t) { t = FMath::Clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }

// ======================================================================== componente
UATMInteractivo::UATMInteractivo()
{
	PrimaryComponentTick.bCanEverTick = false;     // no tiene logica por cuadro: la decide el jugador
}

void UATMInteractivo::Interactuar(UATMInteraccion* Jugador)
{
	if (Jugador) Jugador->EmpezarAccion(this);
}

FVector UATMInteractivo::PuntoObjetivo() const
{
	AActor* A = GetOwner();
	if (!A) return FVector::ZeroVector;
	if (!Datos.Socket.IsNone())
	{
		// malla animada: la que se ve (la capa de vida de Trabajo oculta la original y muestra una copia)
		TArray<USkeletalMeshComponent*> Mallas; A->GetComponents(Mallas);
		for (USkeletalMeshComponent* M : Mallas)
			if (M && M->IsVisible() && M->DoesSocketExist(Datos.Socket)) return M->GetSocketLocation(Datos.Socket);
		for (USkeletalMeshComponent* M : Mallas)
			if (M && M->DoesSocketExist(Datos.Socket)) return M->GetSocketLocation(Datos.Socket);
	}
	if (UPrimitiveComponent* P = Cast<UPrimitiveComponent>(A->GetRootComponent())) return P->Bounds.Origin;
	return A->GetActorLocation();
}

void UATMInteractivo::Resaltar(bool bSi, UMaterialInterface* Mat)
{
	if (bSi == bResaltado) return;
	bResaltado = bSi;
	if (!Datos.bResaltar || !Mat || !GetOwner()) return;
	TArray<UStaticMeshComponent*> Ms; GetOwner()->GetComponents(Ms);
	for (UStaticMeshComponent* M : Ms) if (M && M == GetOwner()->GetRootComponent()) M->SetOverlayMaterial(bSi ? Mat : nullptr);
}

// ======================================================================== jugador
void UATMInteraccion::Iniciar(APlayerController* InPC, ACameraActor* InCam, float InFov, UObject* FuenteMedia, UObject* FuenteBold)
{
	PC = InPC; Cam = InCam; FovBase = FovActual = FovObjetivo = InFov;
	auto Fuente = [](UObject* Cara, float Tam, const ANSICHAR* Estilo) -> FSlateFontInfo
	{
		if (UFontFace* F = Cast<UFontFace>(Cara))
		{
			TSharedRef<FStandaloneCompositeFont> C = MakeShared<FStandaloneCompositeFont>();
			FTypefaceEntry TE; TE.Name = TEXT("Regular"); TE.Font = FFontData(F); C->DefaultTypeface.Fonts.Add(TE);
			return FSlateFontInfo(TSharedPtr<const FCompositeFont>(C), Tam, TEXT("Regular"));
		}
		return FCoreStyle::GetDefaultFontStyle(Estilo, Tam);
	};
	FMedia = Fuente(FuenteMedia, 11.5f, "Regular"); FMedia.LetterSpacing = 90;
	FBold = Fuente(FuenteBold, 10.f, "Bold");
	// los objetos que acompanan (agua del vaso) viajan pegados a su objeto
	for (const TWeakObjectPtr<UATMInteractivo>& W : Lista)
		if (UATMInteractivo* C = W.Get())
		{
			for (AActor* A : C->Acompanan) if (A && C->GetOwner()) A->AttachToActor(C->GetOwner(), FAttachmentTransformRules::KeepWorldTransform);
			if (C->Datos.Accion == EATMAccion::Hojear) ArmarCarpeta(C);
		}
	for (const TWeakObjectPtr<UATMInteractivo>& W : Lista) if (W.IsValid() && !W->Datos.bActivoAlInicio) W->bHabilitado = false;
	// personas de la escena (para no chocarlas al ir a la cafetera)
	if (PC.IsValid() && PC->GetWorld())
		for (TActorIterator<ASkeletalMeshActor> It(PC->GetWorld()); It; ++It)
		{
			if (Ignorar.Contains(TWeakObjectPtr<AActor>(*It))) continue;
			TArray<USkeletalMeshComponent*> Ms; It->GetComponents(Ms);
			for (USkeletalMeshComponent* M : Ms) Gente.Add(M);
		}
	UE_LOG(LogATMInt, Display, TEXT("ATM interacciones: %d objetos"), Lista.Num());
}

FTransform UATMInteraccion::Ojo() const
{
	return Cam.IsValid() ? FTransform(Cam->GetActorRotation(), Cam->GetActorLocation()) : FTransform::Identity;
}

FTransform UATMInteraccion::EnMano(const FVector& Pos, const FRotator& Rot, bool bVertical) const
{
	const FTransform O = Ojo();
	if (!bVertical) return FTransform(Rot, Pos) * O;
	const FRotator GiroCabeza(0.f, O.Rotator().Yaw, 0.f);
	return FTransform(GiroCabeza.Quaternion() * Rot.Quaternion(), O.TransformPosition(Pos));
}

bool UATMInteraccion::KeyJust(const FKey& K) const
{
	if (bSimEste && Simulada == K) return true;
	return PC.IsValid() && PC->WasInputKeyJustPressed(K);
}

bool UATMInteraccion::LineaDeVista(const FTransform& O, UATMInteractivo* C, const FVector& P) const
{
	UWorld* W = C->GetWorld();
	if (!W) return false;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ATMInteraccion), false);
	for (const TWeakObjectPtr<AActor>& A : Ignorar) if (A.IsValid()) Q.AddIgnoredActor(A.Get());
	Q.AddIgnoredActor(C->GetOwner());
	for (AActor* A : C->Acompanan) if (A) Q.AddIgnoredActor(A);
	FHitResult H;
	const FVector D = O.GetLocation();
	if (!W->LineTraceSingleByChannel(H, D, P, ECC_Visibility, Q)) return true;
	return H.Distance >= FVector::Dist(D, P) - C->Datos.Radio * 0.6f;
}

UATMInteractivo* UATMInteraccion::Elegir(const FTransform& O) const
{
	const FVector D = O.GetLocation(), F = O.GetRotation().GetForwardVector();
	UATMInteractivo* Mejor = nullptr; float MejorS = 1.f;
	for (const TWeakObjectPtr<UATMInteractivo>& W : Lista)
	{
		UATMInteractivo* C = W.Get();
		if (!C || !C->PuedeInteractuar(this) || !C->GetOwner() || C->GetOwner()->IsHidden()) continue;
		if (C->Datos.Accion == EATMAccion::Cafe && (Restante < 16.f || C->Datos.Ruta.Num() < 2 || !RutaLibre(C->Datos.Ruta))) continue;
		const FVector P = C->PuntoObjetivo();
		const FVector V = P - D; const float Dist = V.Size();
		if (Dist < 1.f || Dist > C->Datos.Distancia) continue;
		const float Ang = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(F, V / Dist), -1.f, 1.f)));
		const float Tol = FMath::RadiansToDegrees(FMath::Atan(C->Datos.Radio / Dist)) + 1.5f;   // objeto centrado en pantalla
		const float S = Ang / Tol;
		if (S < MejorS) { MejorS = S; Mejor = C; }
	}
	if (Mejor && !LineaDeVista(O, Mejor, Mejor->PuntoObjetivo())) return nullptr;
	return Mejor;
}

void UATMInteraccion::FijarMirada(bool bSi)
{
	bMiradaFija = bSi;
	if (bSi && PC.IsValid()) MiradaFija = PC->GetControlRotation();
}

void UATMInteraccion::Mover(const FTransform& Tr)
{
	if (AActor* A = Activo.IsValid() ? Activo->GetOwner() : nullptr)
	{
		FTransform T2 = Tr; T2.SetScale3D(Origen.GetScale3D());     // la escala del objeto no cambia
		A->SetActorTransform(T2, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

FTransform UATMInteraccion::Lugar() const
{
	if (bOrigenPegado && Activo.IsValid() && Activo->GetOwner())
		if (USceneComponent* R = Activo->GetOwner()->GetRootComponent())
			if (USceneComponent* P = R->GetAttachParent())
				return OrigenRel * P->GetSocketTransform(R->GetAttachSocketName());
	return Origen;
}

void UATMInteraccion::Sonar(const TArray<TObjectPtr<USoundBase>>& L, float VolRel)
{
	if (L.Num() == 0 || !Activo.IsValid()) return;
	// v16: variante al azar, sin repetir la anterior de esa misma lista
	int32 i = FMath::RandRange(0, L.Num() - 1);
	if (L.Num() > 1) { const int32* U = UltimaVariante.Find(&L); if (U && *U == i) i = (i + FMath::RandRange(1, L.Num() - 1)) % L.Num(); }
	UltimaVariante.Add(&L, i);
	if (USoundBase* S = L[i])
		UGameplayStatics::PlaySound2D(Activo.Get(), S, Activo->Datos.Volumen * VolRel, FMath::FRandRange(0.96f, 1.04f));
}

void UATMInteraccion::EmpezarAccion(UATMInteractivo* C)
{
	if (!C || Ocupado() || !C->GetOwner()) return;
	Activo = C; T = 0.f; Fase = 0; bVolviendo = false; bRapido = false; PitchExtra = 0.f; TFueraDeVista = 0.f; Giro = 0;
	C->Resaltar(false, MatResalte);
	Origen = C->GetOwner()->GetActorTransform();
	Desde = Origen;
	{
		USceneComponent* R = C->GetOwner()->GetRootComponent();
		bOrigenPegado = R && R->GetAttachParent() != nullptr;
		if (bOrigenPegado) OrigenRel = R->GetRelativeTransform();
	}
	switch (C->Datos.Accion)
	{
	case EATMAccion::Beber:    Estado = EEstado::Beber; FijarMirada(true); break;
	case EATMAccion::Observar: Estado = EEstado::Observar; FovObjetivo = C->Datos.FovZoom; break;
	case EATMAccion::Hojear:   Estado = EEstado::Hojear; FijarMirada(true); Pagina = 1; Apertura = 0.f; PonerPaginas(); break;
	case EATMAccion::Cafe:
	{
		Estado = EEstado::Cafe; FijarMirada(true);
		RutaAcum.Reset(); RutaLen = 0.f; RutaAcum.Add(0.f);
		for (int32 i = 1; i < C->Datos.Ruta.Num(); ++i) { RutaLen += FVector::Dist(C->Datos.Ruta[i - 1], C->Datos.Ruta[i]); RutaAcum.Add(RutaLen); }
		CafeS = 0.f; CafeVel = 0.f; TPaso = 0.f; PasoDist = 0.f;
		CamDesde = Ojo();
		CafeYaw = CamDesde.Rotator().Yaw;
		if (AActor* V = C->Datos.Vasito) { VasitoOrigen = V->GetActorTransform(); VasitoOff = V->GetActorLocation() - V->GetComponentsBoundingBox(true).GetCenter(); V->SetActorEnableCollision(false); }
		OcultarCuerpo(true, C->Datos);
		break;
	}
	case EATMAccion::Comer:
	{
		Estado = EEstado::Comer; FijarMirada(true);
		const FVector DirR = Origen.GetRotation().RotateVector(C->Datos.EjePuntas.GetSafeNormal());
		TenYawResto = DirR.Rotation().Yaw; TenPitchResto = DirR.Rotation().Pitch;
		const FVector AComida = C->Datos.PuntoComida - Ojo().GetLocation();
		TenYawComida = TenYawResto + FRotator::NormalizeAxis(AComida.Rotation().Yaw - TenYawResto);   // continuo, sin saltos de 360
		break;
	}
	default:                   Estado = EEstado::Leer; FijarMirada(true); break;
	}
	if (Estado != EEstado::Observar && Estado != EEstado::Cafe)
	{
		C->GetOwner()->SetActorEnableCollision(false);
		Sonar(C->Datos.SonidoTomar, Estado == EEstado::Comer && C->Datos.SonidoExtra.Num() ? 0.7f : 1.f);
	}
	OcultarAviso();
	UE_LOG(LogATMInt, Display, TEXT("ATM interaccion: %s (%s)"), *C->Datos.Texto.ToString(), *C->GetOwner()->GetActorNameOrLabel());
}

void UATMInteraccion::Terminar()
{
	if (UATMInteractivo* C = Activo.Get())
	{
		if (Estado != EEstado::Observar && Estado != EEstado::Cafe && C->GetOwner())
		{
			if (bOrigenPegado && C->GetOwner()->GetRootComponent()) C->GetOwner()->GetRootComponent()->SetRelativeTransform(OrigenRel, false, nullptr, ETeleportType::TeleportPhysics);
			else C->GetOwner()->SetActorTransform(Origen, false, nullptr, ETeleportType::TeleportPhysics);
			C->GetOwner()->SetActorEnableCollision(true);
		}
		UE_LOG(LogATMInt, Display, TEXT("ATM interaccion terminada: %s"), *C->Datos.Texto.ToString());
		if (Estado != EEstado::Observar && C->GetOwner())
		{
			const FTransform Ahora = C->GetOwner()->GetActorTransform();
			UE_LOG(LogATMInt, Display, TEXT("ATM vuelve a su lugar: %s (diferencia %.4f cm, %.4f grados)"), *C->GetOwner()->GetActorNameOrLabel(),
				FVector::Dist(Ahora.GetLocation(), Origen.GetLocation()), FMath::RadiansToDegrees(Ahora.GetRotation().AngularDistance(Origen.GetRotation())));
		}
		C->Usos++;
		if (C->Datos.MaxUsos > 0 && C->Usos >= C->Datos.MaxUsos) C->bHabilitado = false;
	}
	if (Estado == EEstado::Hojear) { Apertura = 0.f; Pagina = 1; Giro = 0; PonerPaginas(); }
	if (Bocado) Bocado->SetVisibility(false);
	Estado = EEstado::Libre; Activo.Reset(); FijarMirada(false); PitchExtra = 0.f; FovObjetivo = FovBase; Fase = 0; T = 0.f;
	TElegir = 0.f;
}

void UATMInteraccion::Cerrar(bool bRap)
{
	if (!Ocupado()) return;
	bRapido = bRapido || bRap;
	UATMInteractivo* C = Activo.Get();
	if (!C) { Terminar(); return; }
	const FTransform Ahora = C->GetOwner()->GetActorTransform();
	switch (Estado)
	{
	case EEstado::Beber:    if (Fase < 3) { Fase = 3; T = 0.f; Desde = Ahora; } break;
	case EEstado::Observar: if (Fase < 2) { Fase = 2; T = 0.f; } break;
	case EEstado::Leer:     if (Fase < 2) { Fase = 2; T = 0.f; Desde = Ahora; } break;
	case EEstado::Comer:    if (Fase < 5) { Fase = 5; T = 0.f; Desde = Ahora; if (Bocado) Bocado->SetVisibility(false); } break;
	case EEstado::Hojear:   if (Fase < 3) { Fase = 3; T = 0.f; Giro = 0; PonerPaginas(); } break;
	case EEstado::Cafe:     break;       // el viaje a la cafetera termina solo (corto, y solo empieza si hay tiempo)
	default: break;
	}
}

void UATMInteraccion::Finalizar()
{
	if (Estado == EEstado::Cafe && Activo.IsValid())
	{
		OcultarCuerpo(false, Activo->Datos);
		if (AActor* V = Activo->Datos.Vasito) V->SetActorTransform(VasitoOrigen);
	}
	if (Ocupado())
	{
		if (Cam.IsValid() && Cam->GetCameraComponent()) Cam->GetCameraComponent()->SetFieldOfView(FovBase);
		FovActual = FovBase;
		Terminar();
	}
	if (Mirado.IsValid()) Mirado->Resaltar(false, MatResalte);
	Mirado.Reset();
	QuitarAviso();
	if (BisagraTapa) DesarmarCarpeta();
}

// ------------------------------------------------------------------------ antes de la camara
void UATMInteraccion::PreCamara(float Dt, bool bDisponible)
{
	bDisponibleAhora = bDisponible;
	bSimEste = bSimulada; bSimulada = false;
	if (!PC.IsValid() || !Cam.IsValid()) return;
	if (!bDisponible && Ocupado()) Cerrar(true);     // evento importante: se devuelve todo solo

	const float Esc = bRapido ? 0.55f : 1.f;
	UATMInteractivo* C = Activo.Get();
	if (Ocupado() && !C) Terminar();

	if (!Ocupado())
	{
		// elegir el objeto mirado (no hace falta cada cuadro)
		TElegir -= Dt;
		UATMInteractivo* Nuevo = Mirado.Get();
		if (TElegir <= 0.f) { TElegir = 0.06f; Nuevo = bDisponible ? Elegir(Ojo()) : nullptr; }
		if (Nuevo != Mirado.Get())
		{
			if (Mirado.IsValid()) Mirado->Resaltar(false, MatResalte);
			Mirado = Nuevo;
			if (Nuevo) Nuevo->Resaltar(true, MatResalte);
		}
		if (Nuevo && bDisponible && KeyJust(EKeys::E)) { Nuevo->Interactuar(this); C = Activo.Get(); }
	}
	else if (C)
	{
		T += Dt;
		const FATMInteractivoDatos& D = C->Datos;
		switch (Estado)
		{
		case EEstado::Observar:
		{
			const FVector P = C->PuntoObjetivo();
			const FVector V = (P - Ojo().GetLocation());
			if (Fase == 0)
			{
				// acercamiento suave y un leve ajuste de la mirada hacia la cara
				const FRotator CR = PC->GetControlRotation();
				const FRotator Obj = V.Rotation();
				const float K = 1.f - FMath::Exp(-2.2f * Dt);
				const FRotator Nueva(CR.Pitch + FRotator::NormalizeAxis(Obj.Pitch - CR.Pitch) * K, CR.Yaw + FRotator::NormalizeAxis(Obj.Yaw - CR.Yaw) * K, 0.f);
				PC->SetControlRotation(Nueva);
				if (T >= 0.42f) { Fase = 1; T = 0.f; }
			}
			if (Fase <= 1)
			{
				const float Ang = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Ojo().GetRotation().GetForwardVector(), V.GetSafeNormal()), -1.f, 1.f)));
				const bool bFuera = Ang > 17.f || V.Size() > D.Distancia * 1.1f || !LineaDeVista(Ojo(), C, P);
				TFueraDeVista = bFuera ? TFueraDeVista + Dt : 0.f;
				if (TFueraDeVista > 0.3f || (Fase == 1 && KeyJust(EKeys::E))) { Fase = 2; T = 0.f; }
			}
			if (Fase == 2 && T >= 0.36f) Terminar();
			break;
		}
		case EEstado::Beber:
			if (Fase == 0 && T >= 0.6f * Esc) { Fase = 1; T = 0.f; Desde = C->GetOwner()->GetActorTransform(); Sonar(D.SonidoExtra, 0.8f); }   // v16: el agua se mueve
			else if (Fase == 1 && T >= 0.5f * Esc) { Fase = 2; T = 0.f; Sonar(D.SonidoAccion); }
			else if (Fase == 2)
			{
				if (T >= 0.95f && T - Dt < 0.95f && !bRapido) Sonar(D.SonidoAccion, 0.85f);
				if (T >= 1.6f * Esc) { Fase = 3; T = 0.f; Desde = C->GetOwner()->GetActorTransform(); }
			}
			else if (Fase == 3 && T >= 0.45f * Esc)
			{
				if (D.bDesaparecer) { C->bHabilitado = false; C->GetOwner()->SetActorHiddenInGame(true); Terminar(); break; }
				Fase = 4; T = 0.f; Desde = C->GetOwner()->GetActorTransform();
			}
			else if (Fase == 4 && T >= 0.62f * Esc) { Sonar(D.SonidoDejar); Terminar(); }
			break;
		case EEstado::Cafe:
		{
			// 0 levantarse, 1 caminar, 2 mirar la maquina, 3 vasito bajo el pico, 4 se prepara, 5 agarrar el vasito,
			// 6 darse vuelta, 7 volver, 8 sentarse y dejar el cafe en la mesita
			static const float Dur[] = { 1.1f, -1.f, 0.6f, 0.65f, 2.6f, 0.5f, 0.5f, -1.f, 0.95f };   // la vuelta es mas rapida
			if (Fase == 0 && T <= Dt) Sonar(D.SonidoTomar, 0.8f);
			if (Fase == 3 && T <= Dt) Sonar(D.SonidoDejar, 0.6f);
			if (Fase == 4 && T <= Dt) Sonar(D.SonidoMaquina, 1.f);
			if (Fase == 8 && T <= Dt) Sonar(D.SonidoTomar, 0.6f);
			const bool bCamina = (Fase == 1 || Fase == 7);
			if (bCamina)
			{
				const FVector P = EnRuta(D.Ruta, CafeS);
				FVector Tan; EnRuta(D.Ruta, FMath::Clamp(CafeS + (Fase == 1 ? 1.f : -1.f), 0.f, RutaLen), &Tan);
				const FVector Dir = (Fase == 1 ? 1.f : -1.f) * Tan;
				const float Obj = AlguienAdelante(P, Dir) ? 0.f : D.Velocidad * (Fase == 7 ? 1.55f : 1.f);
				CafeVel = FMath::FInterpTo(CafeVel, Obj, Dt, Obj > CafeVel ? 3.f : 8.f);
				const float Paso = CafeVel * Dt;
				CafeS = FMath::Clamp(CafeS + (Fase == 1 ? Paso : -Paso), 0.f, RutaLen);
				PasoDist += Paso;
				if (PasoDist >= 62.f) { PasoDist = 0.f; Sonar(D.SonidoPasos, 0.55f); }
				if ((Fase == 1 && CafeS >= RutaLen - 0.5f) || (Fase == 7 && CafeS <= 0.5f)) { Fase += 1; T = 0.f; CamDesde = CamCafe; }
			}
			else if (Fase < 9 && Dur[Fase] > 0.f && T >= Dur[Fase])
			{
				Fase += 1; T = 0.f; CamDesde = CamCafe;
				if (Fase == 1 || Fase == 7) CafeVel = 0.f;
				if (Fase == 9)
				{
					// sentado otra vez: el cafe queda en la mesita y se puede tomar
					OcultarCuerpo(false, D);
					if (AActor* V = D.Vasito)
					{
						MoverVasito(D.VasitoMesa, FRotator(0.f, VasitoOrigen.Rotator().Yaw, 0.f));
						if (UATMInteractivo* K = V->FindComponentByClass<UATMInteractivo>()) K->bHabilitado = true;
					}
					Terminar();
				}
			}
			break;
		}
		case EEstado::Comer:
		{
			// 0 sube sobre el plato, 1 pincha, 2 sube, 3 a la boca, 4 pausa, 5 vuelve a la mesa
			static const float DurC[] = { 0.55f, 0.3f, 0.25f, 0.55f, 0.6f, 0.65f };
			if (Fase == 1 && T <= Dt) Sonar(D.SonidoExtra.Num() ? D.SonidoExtra : D.SonidoTomar, D.SonidoExtra.Num() ? 0.9f : 0.7f);   // tenedor contra el plato
			if (Fase == 4 && T <= Dt) Sonar(D.SonidoAccion, 1.f);                 // bocado
			if (T >= DurC[Fase] * Esc)
			{
				if (Fase == 5) { Sonar(D.SonidoDejar, 0.6f); Terminar(); break; }
				Fase += 1; T = 0.f; Desde = C->GetOwner()->GetActorTransform();
			}
			break;
		}
		case EEstado::Leer:
			if (Fase == 0 && T >= 0.5f * Esc) { Fase = 1; T = 0.f; }
			else if (Fase == 1 && ((D.Segundos > 0.f && T >= D.Segundos) || KeyJust(EKeys::E))) { Fase = 2; T = 0.f; Desde = C->GetOwner()->GetActorTransform(); }
			else if (Fase == 2 && T >= 0.5f * Esc) { Sonar(D.SonidoDejar); Terminar(); }
			break;
		case EEstado::Hojear:
			if (Fase == 0 && T >= 0.62f * Esc) { Fase = 1; T = 0.f; Sonar(D.SonidoAccion); }
			else if (Fase == 1) { Apertura = SuaveI(T / 0.5f); if (T >= 0.5f) { Fase = 2; T = 0.f; Apertura = 1.f; } }
			else if (Fase == 2)
			{
				const int32 N = D.Paginas.Num();
				if (Giro != 0)
				{
					TGiro += Dt;
					if (TGiro >= 0.38f) { if (Giro < 0) Pagina -= 1; Giro = 0; PonerPaginas(); }
				}
				else if (KeyJust(EKeys::E)) { Fase = 3; T = 0.f; }
				else if ((KeyJust(EKeys::D) || KeyJust(EKeys::Right)) && Pagina < N - 1)
				{ Giro = 1; TGiro = 0.f; Pagina += 1; PonerPaginas(); Sonar(D.SonidoAccion, 0.8f); }
				else if ((KeyJust(EKeys::A) || KeyJust(EKeys::Left)) && Pagina > 1)
				{ Giro = -1; TGiro = 0.f; PonerPaginas(); Sonar(D.SonidoAccion, 0.8f); }
			}
			else if (Fase == 3)
			{
				if (T - Dt <= 0.f && !bRapido) Sonar(D.SonidoAccion, 0.7f);
				Apertura = FMath::Min(Apertura, 1.f - SuaveI(T / (0.42f * Esc)));
				if (T >= 0.42f * Esc) { Fase = 4; T = 0.f; Apertura = 0.f; Desde = C->GetOwner()->GetActorTransform(); }
			}
			else if (Fase == 4 && T >= 0.62f * Esc) { Sonar(D.SonidoDejar); Terminar(); }
			break;
		default: break;
		}
	}
	if (bMiradaFija && PC.IsValid())
	{
		// con el objeto en la mano la mirada sube suave hacia el (no queda clavada en la mesa)
		if (Activo.IsValid() && !bVolviendo) MiradaFija.Pitch = FMath::FInterpTo(FRotator::NormalizeAxis(MiradaFija.Pitch), Activo->Datos.PitchMirada, Dt, 3.2f);
		PC->SetControlRotation(MiradaFija);
	}
	bSimulada = false;
}

// ------------------------------------------------------------------------ despues de la camara
void UATMInteraccion::PostCamara(float Dt)
{
	if (!Cam.IsValid()) return;
	const float Esc = bRapido ? 0.55f : 1.f;
	UATMInteractivo* C = Activo.Get();

	// la cabeza acompana el trago (leve)
	const float PitchObj = (Estado == EEstado::Beber && (Fase == 1 || Fase == 2)) ? (Fase == 2 ? 13.f : 6.f) : 0.f;   // la cabeza se inclina hacia atras al tomar
	PitchExtra = FMath::FInterpTo(PitchExtra, PitchObj, Dt, 5.f);
	if (FMath::Abs(PitchExtra) > 0.01f)
	{
		FRotator R = Cam->GetActorRotation(); R.Pitch += PitchExtra;
		Cam->GetRootComponent()->SetWorldRotation(R);
	}
	// FOV (observar): suave, sin saltos
	{
		const float Obj = (Estado == EEstado::Observar && C && Fase <= 1) ? C->Datos.FovZoom : FovBase;
		if (!FMath::IsNearlyEqual(FovActual, Obj, 0.01f))
		{
			FovActual = FMath::FInterpTo(FovActual, Obj, Dt, 7.5f);
			if (FMath::Abs(FovActual - Obj) < 0.05f) FovActual = Obj;
			if (Cam->GetCameraComponent()) Cam->GetCameraComponent()->SetFieldOfView(FovActual);
		}
	}
	if (C && Estado == EEstado::Cafe) PoseCafe(Dt);
	if (C && Estado == EEstado::Comer && C->GetOwner())
	{
		const FATMInteractivoDatos& D = C->Datos;
		const float Esc2 = bRapido ? 0.55f : 1.f;
		const float L = D.LargoPunta;
		// transforms definidos: REPOSO (Origen), COMIDA (punta en la porcion), BOCA (punta frente a la boca)
		const float YawBoca = TenYawComida - 165.f;                  // gira de a poco por un lado (sin saltos de 180)
		auto Pose = [&](float Yaw, float Pitch, const FVector& Punta) -> FTransform
		{
			const FQuat Q = PoseTenedor(D, Yaw, Pitch);
			return FTransform(Q, Punta - Q.RotateVector(D.EjePuntas.GetSafeNormal()) * L, Origen.GetScale3D());
		};
		const FVector SobreComida = D.PuntoComida + FVector(0.f, 0.f, 6.f);
		const FVector Boca = Ojo().TransformPosition(FVector(15.f, -1.f, -2.5f));   // frente a la boca, por encima de los subtitulos
		const float A = SuaveI(T / FMath::Max(0.05f, (Fase == 0 ? 0.55f : Fase == 1 ? 0.3f : Fase == 2 ? 0.25f : Fase == 3 ? 0.55f : Fase == 4 ? 0.6f : 0.65f) * Esc2));
		FTransform Tr = Origen;
		switch (Fase)
		{
		case 0:
		{
			const FTransform B = Pose(TenYawComida, -38.f, SobreComida);
			Tr = FTransform(FQuat::Slerp(Origen.GetRotation(), B.GetRotation(), A), FMath::Lerp(Origen.GetLocation(), B.GetLocation(), A) + FVector(0.f, 0.f, FMath::Sin(A * PI) * 4.f), Origen.GetScale3D());
			break;
		}
		case 1: Tr = Pose(TenYawComida, FMath::Lerp(-38.f, -48.f, A), FMath::Lerp(SobreComida, D.PuntoComida, A)); break;
		case 2: Tr = Pose(TenYawComida, FMath::Lerp(-48.f, -30.f, A), FMath::Lerp(D.PuntoComida, SobreComida, A)); break;
		case 3: Tr = Pose(FMath::Lerp(TenYawComida, YawBoca, A), FMath::Lerp(-30.f, 6.f, A), FMath::Lerp(SobreComida, Boca, A) + FVector(0.f, 0.f, FMath::Sin(A * PI) * 3.f)); break;
		case 4: Tr = Pose(YawBoca, 6.f, Boca + FVector(0.f, 0.f, -FMath::Sin(A * PI) * 0.6f)); break;
		case 5:
		{
			// vuelve por el mismo camino de giro y termina EXACTAMENTE en el reposo
			const FTransform M = Pose(FMath::Lerp(YawBoca, TenYawComida, FMath::Min(A * 1.6f, 1.f)), FMath::Lerp(6.f, -20.f, FMath::Min(A * 1.6f, 1.f)), FMath::Lerp(Boca, SobreComida, FMath::Min(A * 1.6f, 1.f)));
			const float B2 = FMath::Clamp((A - 0.45f) / 0.55f, 0.f, 1.f);
			Tr = FTransform(FQuat::Slerp(M.GetRotation(), Origen.GetRotation(), B2), FMath::Lerp(M.GetLocation(), Origen.GetLocation(), B2) + FVector(0.f, 0.f, FMath::Sin(B2 * PI) * 3.f), Origen.GetScale3D());
			break;
		}
		default: break;
		}
		C->GetOwner()->SetActorTransform(Tr, false, nullptr, ETeleportType::TeleportPhysics);
		// bocado en la punta: aparece al pinchar, se come en la pausa
		if (D.MallaBocado && !Bocado)
		{
			Bocado = NewObject<UStaticMeshComponent>(C->GetOwner(), TEXT("ATM_Bocado"));
			Bocado->SetStaticMesh(D.MallaBocado); if (D.MatBocado) Bocado->SetMaterial(0, D.MatBocado);
			Bocado->SetMobility(EComponentMobility::Movable); Bocado->SetCollisionEnabled(ECollisionEnabled::NoCollision); Bocado->SetCastShadow(false);
			Bocado->SetupAttachment(C->GetOwner()->GetRootComponent()); Bocado->RegisterComponent(); C->GetOwner()->AddInstanceComponent(Bocado);
			Bocado->SetAbsolute(false, false, true); Bocado->SetWorldScale3D(FVector(0.016f, 0.009f, 0.008f));   // un trocito de pasta, no una bola
			Bocado->SetVisibility(false);
		}
		if (Bocado)
		{
			Bocado->SetRelativeLocation(D.EjePuntas.GetSafeNormal() * (L - 1.2f) + D.EjeArriba.GetSafeNormal() * 0.6f);
			Bocado->SetVisibility((Fase == 1 && A > 0.85f) || Fase == 2 || Fase == 3 || (Fase == 4 && A < 0.45f));
		}
	}
	// objeto en la mano
	if (C && Estado != EEstado::Observar && Estado != EEstado::Cafe && Estado != EEstado::Comer && C->GetOwner())
	{
		const FATMInteractivoDatos& D = C->Datos;
		FTransform Mano = EnMano(D.Sostener, D.RotSostener, D.bVertical);
		if (D.bConservarRotacion) Mano.SetRotation(RotMano(D));
		auto Viaje = [&](const FTransform& A, const FTransform& B, float Alfa, float Arco)
		{
			const float S = SuaveI(Alfa);
			FVector L = FMath::Lerp(A.GetLocation(), B.GetLocation(), S) + FVector(0.f, 0.f, FMath::Sin(S * PI) * Arco);
			FQuat Q = FQuat::Slerp(A.GetRotation(), B.GetRotation(), S);
			return FTransform(Q, L);
		};
		FTransform Tr = Mano;
		switch (Estado)
		{
		case EEstado::Beber:
		{
			// junto a la boca: el vaso se acerca derecho, y mientras toma se va inclinando hacia la cara
			// (sobre el eje derecho de la mirada) y sube un poco; despues vuelve a enderezarse
			auto PoseBoca = [&](float Inclina, float Subir) -> FTransform
			{
				FTransform B = EnMano(D.Acercar + FVector(-Subir * 0.6f, 0.f, Subir), D.RotSostener, D.bVertical);
				if (D.bConservarRotacion) B.SetRotation(RotMano(D));        // parte siempre del vaso derecho (sin acumular)
				const FVector Derecha = FRotator(0.f, Ojo().Rotator().Yaw, 0.f).Quaternion().GetRightVector();
				B.SetRotation(FQuat(Derecha, -FMath::DegreesToRadians(Inclina)) * B.GetRotation());
				return B;
			};
			const float Max = D.RotAcercar.Pitch;
			const float Tomar = FMath::Clamp(T / 0.55f, 0.f, 1.f), Final = FMath::Clamp((T - 1.15f) / 0.45f, 0.f, 1.f);
			const float K2 = SuaveI(Tomar) * (1.f - SuaveI(Final) * 0.75f);      // sube, sostiene y empieza a bajar
			if (Fase == 0) Tr = Viaje(Origen, Mano, T / (0.6f * Esc), 5.f);
			else if (Fase == 1) Tr = Viaje(Desde, PoseBoca(Max * 0.2f, 0.f), T / (0.5f * Esc), 0.f);
			else if (Fase == 2)
			{
				Tr = PoseBoca(Max * (0.2f + 0.8f * K2), 4.f * K2);
				if (T >= 0.8f && T - Dt < 0.8f)
				{
					// "arriba" real del vaso = el arriba que tenia apoyado en la mesa, llevado a la pose actual
					const FVector Arriba = (Tr.GetRotation() * Origen.GetRotation().Inverse()).RotateVector(FVector::UpVector);
					const FVector Borde = Tr.GetLocation() + Arriba * 9.f;
					UE_LOG(LogATMInt, Display, TEXT("ATM trago: borde a %.1f cm de los ojos, base a %.1f cm (arriba hacia la cara: %.2f)"),
						FVector::Dist(Borde, Ojo().GetLocation()), FVector::Dist(Tr.GetLocation(), Ojo().GetLocation()),
						FVector::DotProduct(Arriba, (Ojo().GetLocation() - Tr.GetLocation()).GetSafeNormal()));
				}
			}
			else if (Fase == 3) Tr = Viaje(Desde, Mano, T / (0.45f * Esc), 0.f);
			else Tr = Viaje(Desde, Lugar(), T / (0.62f * Esc), 5.f);
			break;
		}
		case EEstado::Leer:
			if (Fase == 0) Tr = Viaje(Origen, Mano, T / (0.5f * Esc), 4.f);
			else if (Fase == 1)
			{
				// la mano no esta quieta del todo
				const float W = UGameplayStatics::GetRealTimeSeconds(C);
				Tr = EnMano(D.Sostener + FVector(0.f, FMath::Sin(W * 0.9f) * 0.25f, FMath::Sin(W * 1.3f) * 0.2f), D.RotSostener + FRotator(FMath::Sin(W * 0.7f) * 0.6f, 0.f, FMath::Sin(W * 1.1f) * 0.5f));
			}
			else Tr = Viaje(Desde, Lugar(), T / (0.5f * Esc), 4.f);
			break;
		case EEstado::Hojear:
			if (Fase == 0) Tr = Viaje(Origen, Mano, T / (0.62f * Esc), 6.f);
			else if (Fase == 4) Tr = Viaje(Desde, Lugar(), T / (0.62f * Esc), 6.f);
			else
			{
				const float W = UGameplayStatics::GetRealTimeSeconds(C);
				Tr = EnMano(D.Sostener + FVector(0.f, FMath::Sin(W * 0.8f) * 0.2f, FMath::Sin(W * 1.2f) * 0.15f), D.RotSostener);
			}
			break;
		default: break;
		}
		Mover(Tr);
	}
	// piezas de la carpeta: siguen a la carpeta, tapa y hoja que se da vuelta
	if (BisagraTapa && BisagraTapa->GetOwner())
	{
		for (const TWeakObjectPtr<UATMInteractivo>& W : Lista)
			if (UATMInteractivo* K = W.Get())
				if (K->Datos.Accion == EATMAccion::Hojear && K->GetOwner())
				{
					const FTransform B = K->GetOwner()->GetActorTransform();
					BisagraTapa->GetOwner()->SetActorTransform(FTransform(B.GetRotation(), B.GetLocation()));
				}
		BisagraTapa->SetRelativeRotation(FRotator(Apertura * 180.f, 0.f, 0.f));
		if (BisagraHoja)
		{
			const bool bVer = Giro != 0;
			HojaFrente->SetVisibility(bVer); HojaDorso->SetVisibility(bVer);
			if (bVer)
			{
				const float A = SuaveI(TGiro / 0.38f);
				const float Ang = Giro > 0 ? A * 179.f : (1.f - A) * 179.f;
				BisagraHoja->SetRelativeRotation(FRotator(Ang, 0.f, 0.f));
			}
		}
	}

	// aviso en pantalla
	if (!Ocupado())
	{
		if (Mirado.IsValid() && bDisponibleAhora) MostrarAviso(TEXT("E"), Mirado->TextoInteraccion().ToString());
		else OcultarAviso();
	}
	else if (Estado == EEstado::Observar && Fase == 1) MostrarAviso(TEXT("E"), TEXT("VOLVER"));
	else if (Estado == EEstado::Hojear && Fase == 2) MostrarAviso(TEXT("A  D"), TEXT("PASAR PÁGINA"), TEXT("E"), TEXT("CERRAR"));
	else if (Estado == EEstado::Leer && Fase == 1) MostrarAviso(TEXT("E"), TEXT("DEJAR"));
	else OcultarAviso();

	// fundido del aviso
	if (Aviso.IsValid())
	{
		const float Obj = bAvisoVisible ? 1.f : 0.f;
		AvisoOpacidad = FMath::FInterpConstantTo(AvisoOpacidad, Obj, Dt, 7.f);
		Aviso->SetRenderOpacity(AvisoOpacidad);
		Aviso->SetVisibility(AvisoOpacidad > 0.01f ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	}
}

// ------------------------------------------------------------------------ carpeta (portfolio)
UStaticMeshComponent* UATMInteraccion::Plano(AActor* Dueno, USceneComponent* Padre, const FName& Nombre)
{
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Dueno, Nombre);
	M->SetStaticMesh(MallaPlano);
	M->SetMobility(EComponentMobility::Movable);
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCastShadow(false);
	M->SetupAttachment(Padre);
	M->RegisterComponent();
	Dueno->AddInstanceComponent(M);
	return M;
}

void UATMInteraccion::TexturaEn(UStaticMeshComponent* M, UTexture2D* Tx)
{
	if (!M || !MatPagina) return;
	UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(M->GetMaterial(0));
	if (!D) { D = UMaterialInstanceDynamic::Create(MatPagina, M); M->SetMaterial(0, D); }
	if (Tx) D->SetTextureParameterValue(TEXT("Pagina"), Tx);
}

void UATMInteraccion::ArmarCarpeta(UATMInteractivo* C)
{
	if (BisagraTapa || !MallaPlano || !MatPagina || !C->GetOwner()) return;
	UWorld* W = C->GetWorld();
	FActorSpawnParameters SP; SP.Name = TEXT("ATM_Carpeta_Piezas");
	AActor* P = W->SpawnActor<AActor>(AActor::StaticClass(), C->GetOwner()->GetActorTransform(), SP);
	if (!P) return;
	USceneComponent* Raiz = NewObject<USceneComponent>(P, TEXT("Raiz"));
	Raiz->SetMobility(EComponentMobility::Movable);
	P->SetRootComponent(Raiz); Raiz->RegisterComponent(); P->AddInstanceComponent(Raiz);
	P->SetActorTransform(FTransform(C->GetOwner()->GetActorRotation(), C->GetOwner()->GetActorLocation()));
	Ignorar.AddUnique(P);

	// la carpeta es una caja de TamPagina (X ancho, Y alto) y ~1.6 cm de espesor, con el lomo del lado -X
	const float Wd = C->Datos.TamPagina.X, Ht = C->Datos.TamPagina.Y;
	const FVector Esc(Wd / 100.f, Ht / 100.f, 1.f);
	const float Arriba = C->GetOwner()->GetRootComponent() ? (C->GetOwner()->GetActorScale3D().Z * 50.f) : 0.8f;
	BisagraTapa = NewObject<USceneComponent>(P, TEXT("BisagraTapa"));
	BisagraTapa->SetMobility(EComponentMobility::Movable); BisagraTapa->SetupAttachment(Raiz); BisagraTapa->RegisterComponent(); P->AddInstanceComponent(BisagraTapa);
	BisagraTapa->SetRelativeLocation(FVector(-Wd * 0.5f, 0.f, Arriba + 0.05f));
	BisagraHoja = NewObject<USceneComponent>(P, TEXT("BisagraHoja"));
	BisagraHoja->SetMobility(EComponentMobility::Movable); BisagraHoja->SetupAttachment(Raiz); BisagraHoja->RegisterComponent(); P->AddInstanceComponent(BisagraHoja);
	BisagraHoja->SetRelativeLocation(FVector(-Wd * 0.5f, 0.f, Arriba + 0.1f));

	PaginaDer = Plano(P, Raiz, TEXT("PaginaDer"));
	PaginaDer->SetRelativeLocation(FVector(0.f, 0.f, Arriba + 0.06f)); PaginaDer->SetRelativeScale3D(Esc * 0.97f);
	TapaFrente = Plano(P, BisagraTapa, TEXT("TapaFrente"));
	TapaFrente->SetRelativeLocation(FVector(Wd * 0.5f, 0.f, 0.03f)); TapaFrente->SetRelativeScale3D(Esc);
	TapaDorso = Plano(P, BisagraTapa, TEXT("TapaDorso"));
	TapaDorso->SetRelativeLocation(FVector(Wd * 0.5f, 0.f, -0.03f)); TapaDorso->SetRelativeRotation(FRotator(0.f, 0.f, 180.f)); TapaDorso->SetRelativeScale3D(Esc);
	HojaFrente = Plano(P, BisagraHoja, TEXT("HojaFrente"));
	HojaFrente->SetRelativeLocation(FVector(Wd * 0.5f, 0.f, 0.01f)); HojaFrente->SetRelativeScale3D(Esc * 0.97f);
	HojaDorso = Plano(P, BisagraHoja, TEXT("HojaDorso"));
	HojaDorso->SetRelativeLocation(FVector(Wd * 0.5f, 0.f, -0.01f)); HojaDorso->SetRelativeRotation(FRotator(0.f, 0.f, 180.f)); HojaDorso->SetRelativeScale3D(Esc * 0.97f);
	// el lado de atras de la tapa y de las hojas: imagen espejada para que se lea derecho
	TapaDorso->SetRelativeScale3D(FVector(Esc.X, -Esc.Y, 1.f));
	HojaDorso->SetRelativeScale3D(FVector(Esc.X * 0.97f, -Esc.Y * 0.97f, 1.f));
	Pagina = 1; Apertura = 0.f; Giro = 0;
	PonerPaginas();
	BisagraTapa->SetRelativeRotation(FRotator::ZeroRotator);
	HojaFrente->SetVisibility(false); HojaDorso->SetVisibility(false);
}

void UATMInteraccion::PonerPaginas()
{
	if (!BisagraTapa) return;
	UATMInteractivo* C = nullptr;
	for (const TWeakObjectPtr<UATMInteractivo>& W : Lista) if (W.IsValid() && W->Datos.Accion == EATMAccion::Hojear) C = W.Get();
	if (!C) return;
	const TArray<TObjectPtr<UTexture2D>>& Pg = C->Datos.Paginas;
	auto Tx = [&](int32 i) -> UTexture2D* { return Pg.IsValidIndex(i) ? Pg[i].Get() : nullptr; };
	TexturaEn(TapaFrente, Tx(0));
	TexturaEn(TapaDorso, C->Datos.Dorso);
	TexturaEn(HojaDorso, C->Datos.Dorso);
	if (Giro > 0) { TexturaEn(HojaFrente, Tx(Pagina - 1)); TexturaEn(PaginaDer, Tx(Pagina)); }        // la hoja de la pagina anterior se va a la izquierda
	else if (Giro < 0) { TexturaEn(HojaFrente, Tx(Pagina - 1)); TexturaEn(PaginaDer, Tx(Pagina)); }   // la anterior vuelve sobre la actual
	else TexturaEn(PaginaDer, Tx(Pagina));
}

void UATMInteraccion::DesarmarCarpeta()
{
	if (BisagraTapa && BisagraTapa->GetOwner()) BisagraTapa->GetOwner()->Destroy();
	BisagraTapa = nullptr; BisagraHoja = nullptr; TapaFrente = TapaDorso = PaginaDer = PaginaIzq = HojaFrente = HojaDorso = nullptr;
}

// ------------------------------------------------------------------------ aviso
void UATMInteraccion::MostrarAviso(const FString& Tecla, const FString& Texto, const FString& Tecla2, const FString& Texto2)
{
	if (!Aviso.IsValid())
	{
		static FSlateColorBrush Blanco(FLinearColor::White);
		auto Tec = [&](TSharedPtr<STextBlock>& Txt) -> TSharedRef<SWidget>
		{
			// tecla: borde fino claro y fondo oscuro translucido
			return SNew(SBorder).BorderImage(&Blanco).BorderBackgroundColor(FLinearColor(1.f, 1.f, 1.f, 0.6f)).Padding(FMargin(1.f))
				[
					SNew(SBorder).BorderImage(&Blanco).BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.35f)).Padding(FMargin(6.f, 1.f, 6.f, 1.f)).VAlign(VAlign_Center)
					[ SAssignNew(Txt, STextBlock).Font(FBold).ColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.92f)) ]
				];
		};
		auto Lbl = [&](TSharedPtr<STextBlock>& Txt) -> TSharedRef<SWidget>
		{
			return SAssignNew(Txt, STextBlock).Font(FMedia).ColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.88f))
				.ShadowOffset(FVector2D(0.f, 1.f)).ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.45f));
		};
		TSharedPtr<SHorizontalBox> Parte2;
		Aviso = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 0.f, AvisoAbajo))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Tec(AvisoTecla) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(9.f, 0.f, 0.f, 0.f))[ Lbl(AvisoTexto) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(26.f, 0.f, 0.f, 0.f))
				[
					SAssignNew(Parte2, SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Tec(AvisoTecla2) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(9.f, 0.f, 0.f, 0.f))[ Lbl(AvisoTexto2) ]
				]
			];
		AvisoParte2 = Parte2;
		Aviso->SetVisibility(EVisibility::HitTestInvisible);
		Aviso->SetRenderOpacity(0.f); AvisoOpacidad = 0.f;
		if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(Aviso.ToSharedRef(), 60);
	}
	const FString Clave = Tecla + Texto + Tecla2 + Texto2;
	if (Clave != AvisoActual)
	{
		AvisoActual = Clave;
		AvisoTecla->SetText(FText::FromString(Tecla)); AvisoTexto->SetText(FText::FromString(Texto));
		AvisoTecla2->SetText(FText::FromString(Tecla2)); AvisoTexto2->SetText(FText::FromString(Texto2));
		AvisoParte2->SetVisibility(Tecla2.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		AvisoOpacidad = FMath::Min(AvisoOpacidad, 0.35f);     // al cambiar de texto entra de nuevo, suave
	}
	bAvisoVisible = true;
}

void UATMInteraccion::OcultarAviso() { bAvisoVisible = false; }

void UATMInteraccion::QuitarAviso()
{
	if (Aviso.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Aviso.ToSharedRef());
	Aviso.Reset(); AvisoTexto.Reset(); AvisoTecla.Reset(); AvisoTexto2.Reset(); AvisoTecla2.Reset(); AvisoParte2.Reset();
	bAvisoVisible = false; AvisoActual.Reset();
}

// ------------------------------------------------------------------------ cafe
FVector UATMInteraccion::EnRuta(const TArray<FVector>& R, float S, FVector* Tan) const
{
	if (R.Num() == 0) return FVector::ZeroVector;
	if (R.Num() == 1 || RutaAcum.Num() != R.Num()) { if (Tan) *Tan = FVector::ForwardVector; return R[0]; }
	int32 i = 1;
	while (i < R.Num() - 1 && RutaAcum[i] < S) ++i;
	const float L = FMath::Max(RutaAcum[i] - RutaAcum[i - 1], 1e-3f);
	const float A = FMath::Clamp((S - RutaAcum[i - 1]) / L, 0.f, 1.f);
	if (Tan) *Tan = (R[i] - R[i - 1]).GetSafeNormal2D();
	return FMath::Lerp(R[i - 1], R[i], A);
}

bool UATMInteraccion::AlguienAdelante(const FVector& P, const FVector& Dir) const
{
	for (const TWeakObjectPtr<USkeletalMeshComponent>& W : Gente)
	{
		const USkeletalMeshComponent* M = W.Get();
		if (!M || !M->IsVisible()) continue;
		const FVector Q = M->DoesSocketExist(TEXT("Bip01-Pelvis")) ? M->GetSocketLocation(TEXT("Bip01-Pelvis")) : M->Bounds.Origin;
		FVector V = Q - P; V.Z = 0.f;
		const float Dist = V.Size();
		if (Dist < 75.f && FVector::DotProduct(V / FMath::Max(Dist, 1.f), Dir) > 0.1f) return true;
		if (Dist < 45.f) return true;
	}
	return false;
}

bool UATMInteraccion::RutaLibre(const TArray<FVector>& R) const
{
	for (const TWeakObjectPtr<USkeletalMeshComponent>& W : Gente)
	{
		const USkeletalMeshComponent* M = W.Get();
		if (!M || !M->IsVisible()) continue;
		const FVector Q = M->DoesSocketExist(TEXT("Bip01-Pelvis")) ? M->GetSocketLocation(TEXT("Bip01-Pelvis")) : M->Bounds.Origin;
		for (int32 i = 1; i < R.Num(); ++i)
		{
			const FVector A(R[i - 1].X, R[i - 1].Y, 0.f), B(R[i].X, R[i].Y, 0.f), P(Q.X, Q.Y, 0.f);
			if (FMath::PointDistToSegment(P, A, B) < 80.f) return false;
		}
	}
	return true;
}

void UATMInteraccion::OcultarCuerpo(bool bSi, const FATMInteractivoDatos& D)
{
	if (bSi)
	{
		Ocultados.Reset();
		SombrasApagadas.Reset();
		for (AActor* A : D.Ocultar) if (A && !A->IsHidden())
		{
			A->SetActorHiddenInGame(true); Ocultados.Add(A);
			TArray<UPrimitiveComponent*> Ps; A->GetComponents(Ps);
			for (UPrimitiveComponent* P : Ps) if (P && P->CastShadow) { SombrasApagadas.Add({ P, true }); P->SetCastShadow(false); }   // tampoco su sombra
		}
	}
	else
	{
		for (const TWeakObjectPtr<AActor>& A : Ocultados) if (A.IsValid()) A->SetActorHiddenInGame(false);
		for (const TPair<TWeakObjectPtr<UPrimitiveComponent>, bool>& S : SombrasApagadas) if (S.Key.IsValid()) S.Key->SetCastShadow(S.Value);
		Ocultados.Reset(); SombrasApagadas.Reset();
	}
}

void UATMInteraccion::MoverVasito(const FVector& Centro, const FRotator& Rot)
{
	if (!Activo.IsValid() || !Activo->Datos.Vasito) return;
	Activo->Datos.Vasito->SetActorLocationAndRotation(Centro + VasitoOff, Rot, false, nullptr, ETeleportType::TeleportPhysics);
}

void UATMInteraccion::PoseCafe(float Dt)
{
	UATMInteractivo* C = Activo.Get();
	if (!C || !Cam.IsValid()) return;
	const FATMInteractivoDatos& D = C->Datos;
	const FTransform Cabeza = Ojo();            // donde estaria la camara sentado (la puso el director este cuadro)
	const float Ahora = UGameplayStatics::GetRealTimeSeconds(C);
	FVector Pos = Cabeza.GetLocation(); FRotator Rot = Cabeza.Rotator();
	auto Mira = [&](const FVector& Tan, float Pitch) { return FRotator(Pitch, Tan.IsNearlyZero() ? CafeYaw : Tan.Rotation().Yaw, 0.f); };
	FVector Tan0; EnRuta(D.Ruta, 1.f, &Tan0);
	switch (Fase)
	{
	case 0:      // levantarse: sube y se adelanta, mirando hacia el camino
	{
		const float A = SuaveI(T / 1.1f);
		Pos = FMath::Lerp(CamDesde.GetLocation(), D.Ruta[0], A) + FVector(0.f, 0.f, FMath::Sin(A * PI) * 4.f);
		Rot = FQuat::Slerp(CamDesde.GetRotation(), Mira(Tan0, -6.f).Quaternion(), A).Rotator();
		break;
	}
	case 1: case 7:
	{
		FVector Tan; Pos = EnRuta(D.Ruta, CafeS, &Tan);
		if (Fase == 7) Tan = -Tan;
		const float YawObj = Tan.Rotation().Yaw;
		CafeYaw = CafeYaw + FRotator::NormalizeAxis(YawObj - CafeYaw) * (1.f - FMath::Exp(-5.f * Dt));
		const float Ciclo = (CafeS / 62.f) * PI;     // un paso cada 62 cm
		const float Mov = FMath::Clamp(CafeVel / FMath::Max(D.Velocidad, 1.f), 0.f, 1.f);
		Pos.Z += FMath::Abs(FMath::Sin(Ciclo)) * 1.1f * Mov - 0.5f * Mov;
		Rot = FRotator(-6.f + FMath::Sin(Ciclo * 2.f) * 0.35f * Mov, CafeYaw, FMath::Sin(Ciclo) * 0.5f * Mov);
		if (T < 0.35f) Rot = FQuat::Slerp(CamDesde.GetRotation(), Rot.Quaternion(), SuaveI(T / 0.35f)).Rotator();
		break;
	}
	case 2: case 3: case 4: case 5:
	{
		Pos = D.Ruta.Last();
		const FRotator Obj = D.MiradaDestino;
		Rot = (Fase == 2) ? FQuat::Slerp(CamDesde.GetRotation(), Obj.Quaternion(), SuaveI(T / 0.6f)).Rotator() : Obj;
		Rot.Pitch += FMath::Sin(Ahora * 0.8f) * 0.4f; Rot.Yaw += FMath::Sin(Ahora * 0.6f) * 0.5f;
		break;
	}
	case 6:      // darse vuelta hacia el camino de regreso
	{
		Pos = D.Ruta.Last();
		FVector TanF; EnRuta(D.Ruta, RutaLen - 1.f, &TanF);
		Rot = FQuat::Slerp(CamDesde.GetRotation(), Mira(-TanF, -6.f).Quaternion(), SuaveI(T / 0.5f)).Rotator();
		CafeYaw = Rot.Yaw;
		break;
	}
	case 8:      // sentarse: vuelve a la camara de los ojos
	{
		const float A = SuaveI(T / 0.95f);
		Pos = FMath::Lerp(CamDesde.GetLocation(), Cabeza.GetLocation(), A) + FVector(0.f, 0.f, FMath::Sin(A * PI) * 3.f);
		Rot = FQuat::Slerp(CamDesde.GetRotation(), Cabeza.GetRotation(), A).Rotator();
		break;
	}
	default: break;
	}
	CamCafe = FTransform(Rot, Pos);
	Cam->SetActorLocationAndRotation(Pos, Rot);

	// el vasito
	if (AActor* V = D.Vasito)
	{
		const FVector Mano = CamCafe.TransformPosition(FVector(30.f, 9.f, -15.f));
		const FRotator Recto(0.f, Rot.Yaw, 0.f);
		const FVector Pila = VasitoOrigen.GetLocation() - VasitoOff;
		if (Fase == 3)
		{
			const float A = SuaveI(T / 0.65f);
			MoverVasito(FMath::Lerp(Pila, D.VasitoBajoPico, A) + FVector(0.f, 0.f, FMath::Sin(A * PI) * 6.f), VasitoOrigen.Rotator());
		}
		else if (Fase == 4)
		{
			MoverVasito(D.VasitoBajoPico, VasitoOrigen.Rotator());
			// cae el cafe del pico y el vaso se va llenando
			const float Nivel = FMath::Lerp(0.2f, D.CafeNivel, SuaveI((T - 0.7f) / 1.75f));
			CafeLlenado(T > 0.7f ? Nivel : -1.f, T > 0.6f && T < 2.45f);
		}
		else if (Fase == 5)
		{
			if (T <= Dt) CafeLlenado(D.CafeNivel, false);
			const float A = SuaveI(T / 0.5f);
			MoverVasito(FMath::Lerp(D.VasitoBajoPico, Mano, A), FQuat::Slerp(VasitoOrigen.GetRotation(), Recto.Quaternion(), A).Rotator());
		}
		else if (Fase == 6 || Fase == 7) MoverVasito(Mano, Recto);
		else if (Fase == 8)
		{
			// al sentarse lo deja en la mesita
			const float A = SuaveI((T - 0.25f) / 0.6f);
			MoverVasito(FMath::Lerp(Mano, D.VasitoMesa, A) + FVector(0.f, 0.f, FMath::Sin(A * PI) * 5.f), Recto);
			if (T >= 0.85f && T - Dt < 0.85f) Sonar(D.SonidoDejar, 0.8f);
		}
	}
}

void UATMInteraccion::CafeLlenado(float Nivel, bool bChorro)
{
	UATMInteractivo* C = Activo.Get();
	if (!C || !C->Datos.Vasito) return;
	const FATMInteractivoDatos& D = C->Datos;
	AActor* V = D.Vasito;
	if (!CafeLiquido && D.MallaLiquido && V->GetRootComponent())
	{
		CafeLiquido = NewObject<UStaticMeshComponent>(V, TEXT("ATM_CafeLiquido"));
		CafeLiquido->SetStaticMesh(D.MallaLiquido); CafeLiquido->SetMobility(EComponentMobility::Movable);
		CafeLiquido->SetCollisionEnabled(ECollisionEnabled::NoCollision); CafeLiquido->SetCastShadow(false);
		CafeLiquido->SetupAttachment(V->GetRootComponent()); CafeLiquido->RegisterComponent(); V->AddInstanceComponent(CafeLiquido);
		CafeLiquido->SetAbsolute(false, false, true);
		CafeLiquido->SetVisibility(false);
	}
	if (!CafeChorro && D.MallaChorro && C->GetOwner() && C->GetOwner()->GetRootComponent())
	{
		CafeChorro = NewObject<UStaticMeshComponent>(C->GetOwner(), TEXT("ATM_CafeChorro"));
		CafeChorro->SetStaticMesh(D.MallaChorro); CafeChorro->SetMobility(EComponentMobility::Movable);
		CafeChorro->SetCollisionEnabled(ECollisionEnabled::NoCollision); CafeChorro->SetCastShadow(false);
		CafeChorro->SetupAttachment(C->GetOwner()->GetRootComponent()); CafeChorro->RegisterComponent(); C->GetOwner()->AddInstanceComponent(CafeChorro);
		CafeChorro->SetAbsolute(true, true, true);
		CafeChorro->SetVisibility(false);
	}
	const float H = FMath::Max(D.VasoAlto, 1.f);
	if (CafeLiquido)
	{
		CafeLiquido->SetVisibility(Nivel > 0.f);
		if (Nivel > 0.f)
		{
			const float R = FMath::Lerp(D.VasoRadioAbajo, D.VasoRadioArriba, FMath::Clamp(Nivel / H, 0.f, 1.f)) - 0.05f;
			CafeLiquido->SetRelativeLocation(FVector(0.f, 0.f, Nivel));
			CafeLiquido->SetRelativeRotation(FRotator::ZeroRotator);
			CafeLiquido->SetWorldScale3D(FVector(R, R, 1.f));
		}
	}
	if (CafeChorro)
	{
		CafeChorro->SetVisibility(bChorro);
		if (bChorro)
		{
			const FVector Base = V->GetActorLocation();
			const float Sup = Base.Z + FMath::Max(Nivel, 0.3f);
			const float L = FMath::Max(D.Pico.Z - Sup, 0.1f);
			const float Ancho = 0.18f + 0.03f * FMath::Sin(UGameplayStatics::GetRealTimeSeconds(C) * 40.f);
			CafeChorro->SetWorldLocationAndRotation(D.Pico, FRotator::ZeroRotator);
			CafeChorro->SetWorldScale3D(FVector(Ancho, Ancho, L));
		}
	}
}

// ------------------------------------------------------------------------ comer / vaso: rotaciones a partir de ejes reales
FQuat UATMInteraccion::PoseTenedor(const FATMInteractivoDatos& D, float Yaw, float Pitch) const
{
	// direccion de los dientes en el mundo (yaw/pitch explicitos: sin acumular, sin flips) y "arriba" lo mas vertical posible
	const FVector Dir = FRotator(Pitch, Yaw, 0.f).Vector();
	const FQuat Qd = FRotationMatrix::MakeFromXZ(Dir, FVector::UpVector).ToQuat();
	const FQuat Qb = FRotationMatrix::MakeFromXZ(D.EjePuntas.GetSafeNormal(), D.EjeArriba.GetSafeNormal()).ToQuat();
	return Qd * Qb.Inverse();
}

FQuat UATMInteraccion::RotMano(const FATMInteractivoDatos& D) const
{
	// el vaso en la mano: misma orientacion que en la mesa (derecho), girado solo lo que giro la cabeza desde que se tomo
	return Origen.GetRotation();
}
