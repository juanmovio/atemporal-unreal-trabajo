#include "ATMDirector.h"
#include "ATMTrabVida.h"
#include "ATMInteraccion.h"
#include "ATMReloj.h"
#include "ATMAuditoria.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "AnimationRuntime.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/FontFace.h"
#include "Fonts/CompositeFont.h"
#include "Styling/SlateTypes.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Camera/CameraActor.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "Kismet/GameplayStatics.h"

static bool PuedePisar(int32 Estado);
#include "Camera/CameraComponent.h"
#include "Animation/SkeletalMeshActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "InputCoreTypes.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"

DEFINE_LOG_CATEGORY_STATIC(LogATM, Log, All);
static TAutoConsoleVariable<int32> CVarATMPrueba(TEXT("atm.Prueba"), 0, TEXT("ATEMPORAL: 1 = recorre solo las interacciones de entorno y saca capturas (prueba)"));
static TAutoConsoleVariable<int32> CVarATMDiag(TEXT("atm.Diag"), 0, TEXT("ATEMPORAL: 1 = camara lateral siguiendo al candidato que camina y registro de la caminata (2 = incluye al entrevistador)"));

static FSlateColorBrush GBrushBlanco(FLinearColor::White);
static float Suave(float t) { t = FMath::Clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
static float NAng(float a) { return FRotator::NormalizeAxis(a); }

AATMDirector::AATMDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;      // despues de animar: la camara sigue la cabeza del mismo cuadro
	TextoIntro = FText::FromString(TEXT("Te convocaron para una entrevista para un puesto de trabajo que te interesa. Entrá y tomá asiento."));
	TextoComenzar = FText::FromString(TEXT("Comenzar"));
	TextoContinuar = FText::FromString(TEXT("Continuar"));
}

void AATMDirector::SetMPC(FName Nombre, float Valor)
{
	if (MPC) UKismetMaterialLibrary::SetScalarParameterValue(this, MPC, Nombre, Valor);
}

float AATMDirector::Muestra(const TArray<float>& A, float Ts) const
{
	if (A.Num() == 0) return 0.f;
	const float F = FMath::Clamp(Ts * Fps, 0.f, float(A.Num() - 1));
	const int32 I = FMath::FloorToInt(F); const int32 J = FMath::Min(I + 1, A.Num() - 1);
	return FMath::Lerp(A[I], A[J], F - I);
}

float AATMDirector::TiempoSecuencia() const
{
	if (!Secuencia || !Secuencia->GetSequencePlayer()) return 0.f;
	return float(Secuencia->GetSequencePlayer()->GetCurrentTime().AsSeconds());
}

void AATMDirector::BeginPlay()
{
	Super::BeginPlay();
	SetMPC("Parpadeo", 0.f); SetMPC("Mensaje", 0.f); SetMPC("Continuar", 0.f); SetMPC("Fundido", 0.f);
	if (Secuencia && Secuencia->GetSequencePlayer() && Secuencia->GetSequencePlayer()->IsPlaying())
		Secuencia->GetSequencePlayer()->Stop();                 // la secuencia espera al clic en "Comenzar"

	// ---- v14: sin introduccion. Solo negro, que funde a la escena apenas el jugador esta listo.
	TSharedPtr<SBorder> Fondo;
	Intro = SNew(SOverlay)
		+ SOverlay::Slot()
		[ SAssignNew(Fondo, SBorder).BorderImage(&GBrushBlanco).BorderBackgroundColor(FLinearColor::Black).Padding(0) ];
	Intro->SetVisibility(EVisibility::HitTestInvisible);
	IntroFondo = Fondo; IntroContenido.Reset();
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(Intro.ToSharedRef(), 100);
	UE_LOG(LogATM, Display, TEXT("ATM inicio: negro, la escena arranca sola"));
	if (bVida) PrepararVida();
}

void AATMDirector::EndPlay(const EEndPlayReason::Type Reason)
{
	QuitarWidget(Intro); QuitarWidget(Continuar); QuitarWidget(Salida);
	if (Interaccion) Interaccion->Finalizar();
	if (AudioMusica) AudioMusica->Stop();
	UE_LOG(LogATM, Display, TEXT("ATM sonido: %d pasos reproducidos"), NumPasos);
	if (Aud.IsValid()) Aud->Guardar(TEXT("trabajo"));
	Super::EndPlay(Reason);
}

void AATMDirector::QuitarWidget(TSharedPtr<SWidget>& W)
{
	if (W.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(W.ToSharedRef());
	W.Reset();
}

// ======================================================================== interfaz (sistema de Familia)
FSlateFontInfo AATMDirector::Fuente(UObject* Cara, float Tam, const ANSICHAR* Estilo) const
{
	if (UFontFace* F = Cast<UFontFace>(Cara))
	{
		static TMap<TWeakObjectPtr<UFontFace>, TSharedPtr<const FCompositeFont>> Cache;
		TSharedPtr<const FCompositeFont>* E = Cache.Find(F);
		if (!E)
		{
			TSharedRef<FStandaloneCompositeFont> C = MakeShared<FStandaloneCompositeFont>();
			FTypefaceEntry TE; TE.Name = TEXT("Regular"); TE.Font = FFontData(F); C->DefaultTypeface.Fonts.Add(TE);
			E = &Cache.Add(F, C);
		}
		return FSlateFontInfo(*E, Tam, TEXT("Regular"));
	}
	return FCoreStyle::GetDefaultFontStyle(Estilo, Tam);
}

TSharedRef<SWidget> AATMDirector::BotonAtemporal(const FText& Texto, FOnClicked Click, float Tam)
{
	static FSlateRoundedBoxBrush Pill(FLinearColor::White, 32.f);
	static FSlateRoundedBoxBrush PillH(FLinearColor::White, 32.f);
	Pill.TintColor = FSlateColor(Acento); PillH.TintColor = FSlateColor(AcentoHover);
	static FButtonStyle Estilo = FButtonStyle().SetNormal(Pill).SetHovered(PillH).SetPressed(PillH)
		.SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	Estilo.SetNormal(Pill).SetHovered(PillH).SetPressed(PillH);
	return SNew(SButton).ButtonStyle(&Estilo).ContentPadding(FMargin(46.f, 13.f)).Cursor(EMouseCursor::Hand).OnClicked(Click)
		[ SNew(STextBlock).Text(Texto).Font(Fuente(FuenteBold, Tam, "Bold")).ColorAndOpacity(FLinearColor::White) ];
}

bool AATMDirector::PrepararJugador()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->GetPawn()) return false;
	APawn* P = PC->GetPawn();
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);                                 // la mirada se libera recien al sentarse
	if (ACharacter* C = Cast<ACharacter>(P))
	{
		C->GetCharacterMovement()->SetMovementMode(MOVE_None);
		C->JumpMaxCount = 0;
	}
	P->SetActorEnableCollision(false); P->SetActorHiddenInGame(true);
	if (CamaraOjos)
	{
		CamaraOjos->GetCameraComponent()->SetFieldOfView(FovOjos);
		CamaraOjos->GetRootComponent()->SetUsingAbsoluteRotation(true);
		PC->SetViewTargetWithBlend(CamaraOjos, 0.f);
	}
	// sin introduccion: nada de cursor ni interfaz, la escena arranca sola
	PC->bShowMouseCursor = false;
	PC->SetInputMode(FInputModeGameOnly());
	return true;
}

FReply AATMDirector::OnComenzar()
{
	if (bComenzado) return FReply::Handled();                   // una sola pulsacion
	bComenzado = true;
	TRealInicio = FPlatformTime::Seconds() + 0.3;                // unos cuadros en negro antes del fundido (sin saltos del primer render)
	if (IntroContenido.IsValid()) IntroContenido->SetVisibility(EVisibility::Collapsed);
	if (Intro.IsValid()) Intro->SetVisibility(EVisibility::HitTestInvisible);
	if (Secuencia && Secuencia->GetSequencePlayer())
	{
		Secuencia->GetSequencePlayer()->Play();
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
	// musica de oficina, bajita, entra suave con la escena
	if (Musica)
	{
		AudioMusica = UGameplayStatics::CreateSound2D(this, Musica, VolMusica, 1.f, 0.f, nullptr, false, false);
		if (AudioMusica) AudioMusica->FadeIn(4.f, 1.f);
	}
	if (!AtenPasos)
	{
		AtenPasos = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& A = AtenPasos->Attenuation;
		A.bAttenuate = true; A.bSpatialize = true;
		A.AttenuationShape = EAttenuationShape::Sphere; A.AttenuationShapeExtents = FVector(220.f, 0.f, 0.f);
		A.FalloffDistance = 1500.f; A.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound; A.dBAttenuationAtMax = -32.f;
	}
	UE_LOG(LogATM, Display, TEXT("ATM Comenzar: secuencia iniciada"));
	return FReply::Handled();
}

void AATMDirector::MostrarContinuar()
{
	bFinMostrado = true;
	Continuar = SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 70.f, 60.f))
		[ BotonAtemporal(TextoContinuar, FOnClicked::CreateUObject(this, &AATMDirector::OnContinuar), 21.f) ];
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(Continuar.ToSharedRef(), 90);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI M; M.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); M.SetHideCursorDuringCapture(false);
		PC->SetInputMode(M);
	}
	UE_LOG(LogATM, Display, TEXT("ATM fin de la escena: boton Continuar visible"));
}

FReply AATMDirector::OnContinuar()
{
	if (bContinuado) return FReply::Handled();
	bContinuado = true; TRealContinuar = FPlatformTime::Seconds();
	if (AudioMusica) AudioMusica->FadeOut(1.2f, 0.f);
	if (Continuar.IsValid()) Continuar->SetVisibility(EVisibility::Collapsed);
	// la siguiente etapa todavia no esta conectada: funde a negro y queda en negro (Esc cierra el programa)
	UE_LOG(LogATM, Display, TEXT("ATM_FIN_ETAPA_TRABAJO: Continuar presionado (siguiente etapa no conectada)"));
	return FReply::Handled();
}

void AATMDirector::ActualizarCamara(float Ts)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !CamaraOjos) return;
	float Hs = Rumbo.Num() ? Rumbo[0] : 0.f;
	if (Rumbo.Num())
	{
		const float F = FMath::Clamp(Ts * Fps, 0.f, float(Rumbo.Num() - 1));
		const int32 I = FMath::FloorToInt(F); const int32 J = FMath::Min(I + 1, Rumbo.Num() - 1);
		Hs = Rumbo[I] + NAng(Rumbo[J] - Rumbo[I]) * (F - I);
	}
	const float BaseYaw = -Hs;                                     // rumbo de Blender -> yaw de Unreal
	float Yaw, Pitch;
	if (!bComenzado || Ts < TSentado)
	{
		Yaw = BaseYaw - Muestra(MiradaYaw, Ts); Pitch = Muestra(MiradaPitch, Ts);
		PC->SetControlRotation(FRotator(Pitch, Yaw, 0.f));
	}
	else
	{
		if (!bMiradaLibre)
		{
			bMiradaLibre = true; PC->SetIgnoreLookInput(false);       // desde aca la mirada es del participante
			UE_LOG(LogATM, Display, TEXT("ATM sentado: mirada libre con el mouse (t=%.2f)"), Ts);
		}
		const FRotator CR = PC->GetControlRotation();
		const float Rel = FMath::Clamp(NAng(CR.Yaw - BaseYaw), YawMin, YawMax);
		Pitch = FMath::Clamp(NAng(CR.Pitch), PitchMin, PitchMax);
		Yaw = BaseYaw + Rel;
		if (FMath::Abs(NAng(CR.Yaw - Yaw)) > 0.01f || FMath::Abs(NAng(CR.Pitch) - Pitch) > 0.01f || FMath::Abs(CR.Roll) > 0.01f)
			PC->SetControlRotation(FRotator(Pitch, Yaw, 0.f));
	}
	CamaraOjos->GetRootComponent()->SetWorldRotation(FRotator(Pitch, Yaw, 0.f));
	if (CuerpoCabeza && CuerpoCabeza->GetSkeletalMeshComponent())
	{
		const FTransform T = CuerpoCabeza->GetSkeletalMeshComponent()->GetSocketTransform(HuesoCabeza, RTS_World);
		// el cuello acompana solo parte de la inclinacion: al mirar hacia abajo se ve el torso
		const FRotator Rn(Pitch * 0.35f, Yaw, 0.f);
		CamaraOjos->GetRootComponent()->SetWorldLocation(T.GetLocation() + Rn.RotateVector(OjosOffset));
	}
}

void AATMDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bJugadorListo) { bJugadorListo = PrepararJugador(); if (!bJugadorListo) return; PrepararInteracciones(GetWorld()->GetFirstPlayerController()); }
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && PC->WasInputKeyJustPressed(EKeys::Escape))
	{
		// v15: con un objeto en la mano, Esc solo lo devuelve
		if (Interaccion && Interaccion->Ocupado()) Interaccion->Cerrar(false);
		else { UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false); return; }
	}

	if (!bComenzado) { OnComenzar(); ActualizarCamara(0.f); return; }   // v14: arranca sola, sin boton

	const double Ahora = FPlatformTime::Seconds();
	float Ts = TiempoSecuencia();
	if (Ts >= Duracion - 2.f / Fps)
	{
		if (TRealFinEscena < 0.0) TRealFinEscena = Ahora;
		Ts = FMath::Max(Ts, Duracion + float(Ahora - TRealFinEscena));
	}
	// v15: interacciones de entorno, solo mientras espera sentado (nunca durante el final)
	if (CVarATMPrueba.GetValueOnGameThread() == 2) PruebaReloj(Ts);
	else if (CVarATMPrueba.GetValueOnGameThread() >= 3) PruebaAuditoria(Ts);
	else if (CVarATMPrueba.GetValueOnGameThread() > 0) Prueba(Ts, DeltaSeconds);
	if (EnRodillas && !bEnRodillas && bMiradaLibre && Ts >= TSentado + 0.4f) PonerEnRodillas();
	if (Interaccion)
	{
		const bool bDisp = bInteracciones && bMiradaLibre && !bEnding && Ts >= TSentado + InteraccionesDesde && Ts < TFinInteracciones;
		Interaccion->TiempoRestante(TFinInteracciones - Ts);
		Interaccion->PreCamara(DeltaSeconds, bDisp);
		// mientras va a la cafetera la escena espera: nadie se mueve hasta que vuelve a sentarse
		const bool bCafe = Interaccion->EnCafe();
		if (bCafe != bSecuenciaEnPausa && Secuencia && Secuencia->GetSequencePlayer())
		{
			if (bCafe) Secuencia->GetSequencePlayer()->Pause(); else Secuencia->GetSequencePlayer()->Play();
			bSecuenciaEnPausa = bCafe;
			UE_LOG(LogATM, Display, TEXT("ATM escena %s (cafe)"), bCafe ? TEXT("en pausa") : TEXT("sigue"));
		}
	}
	if (bPruebaMira && PC && (!Interaccion || !Interaccion->Ocupado() || Interaccion->Observando())) PC->SetControlRotation((PruebaMira - CamaraOjos->GetActorLocation()).Rotation());
	ActualizarCamara(FMath::Min(Ts, Duracion));
	if (Interaccion) Interaccion->PostCamara(DeltaSeconds);

	// transicion del negro a la vista
	if (IntroFondo.IsValid())
	{
		const float A = 1.f - Suave(float(Ahora - TRealInicio) / FMath::Max(0.05f, FundidoEntrada));
		IntroFondo->SetBorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, A));
		if (A <= 0.f) { IntroFondo.Reset(); IntroContenido.Reset(); QuitarWidget(Intro); }
	}
	// capa de pantalla
	SetMPC("Parpadeo", Muestra(Parpadeo, FMath::Min(Ts, Duracion)));
	SetMPC("Mensaje", Suave((Ts - TMensaje) / 1.2f));
	if (Ts >= Duracion && !bEnding) IniciarFinal();                  // v14: sin boton Continuar
	if (bVida) ActualizarVida(FMath::Min(TiempoSecuencia(), Duracion), DeltaSeconds);
	if (CVarATMPrueba.GetValueOnGameThread() >= 3)
	{
		if (!Aud.IsValid())
		{
			Aud = MakeShared<FATMAuditoria>();
			for (FATMVidaPj& P : Vida) if (USkeletalMeshComponent* V = P.Visible.IsValid() ? P.Visible.Get() : P.Fuente.Get()) Aud->Agregar(V, P.Actor.IsValid() ? P.Actor->GetActorNameOrLabel() : V->GetName());
			for (FATMVidaPj& P : Vida) if (P.Fuente.IsValid() && P.Fuente->GetOwner()) Aud->Ignorar.Add(P.Fuente->GetOwner());
			if (CuerpoCabeza) Aud->Ignorar.Add(CuerpoCabeza);
		}
		Aud->Tick(GetWorld(), FMath::Min(TiempoSecuencia(), Duracion), DeltaSeconds);
	}
	// pasos: de los personajes y del participante
	if (Pasos.Num() > 0 && Ts < Duracion)
	{
		const float DtP = FMath::Clamp(DeltaSeconds, 0.001f, 0.1f);
		for (FATMVidaPj& P : Vida) if (USkeletalMeshComponent* C = P.Visible.IsValid() ? P.Visible.Get() : P.Fuente.Get()) Pisadas(C, P.Pisada, P.R, Ts, DtP, false, PuedePisar(P.Estado));
		if (CuerpoCabeza && CuerpoCabeza->GetSkeletalMeshComponent()) Pisadas(CuerpoCabeza->GetSkeletalMeshComponent(), PisadaJugador, RPasos, Ts, DtP, true, Ts < TSentado + 0.3f);
	}
	if (Ts < Duracion) SonidoPuertas(FMath::Clamp(DeltaSeconds, 0.001f, 0.1f));
	// la musica baja un poco cuando aparece el mensaje final
	if (AudioMusica && !bContinuado)
	{
		const float Obj = Ts >= TMensaje ? MusicaDuranteMensaje : 1.f;
		const float Ant = MusicaNivel;
		MusicaNivel = FMath::FInterpTo(MusicaNivel, Obj, DeltaSeconds, 1.2f);
		if (FMath::Abs(MusicaNivel - Ant) > 0.0005f) AudioMusica->SetVolumeMultiplier(VolMusica * MusicaNivel);
	}
	if (bVida) Diagnostico(FMath::Min(TiempoSecuencia(), Duracion), DeltaSeconds);
	// v14: fundido a negro y cierre automatico de la aplicacion
	if (bEnding && SalidaFondo.IsValid())
	{
		const float A = Suave(float(Ahora - TRealFinal) / FundidoSalida);
		SalidaFondo->SetBorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, A));
		if (!bSaliendo && Ahora - TRealFinal >= FundidoSalida + 0.25)
		{
			bSaliendo = true;
			UE_LOG(LogATM, Display, TEXT("ATM_FIN_ETAPA_TRABAJO: fin de la escena, cierre automatico"));
			if (GLog) GLog->Flush();
			UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false);
		}
	}
}

void AATMDirector::IniciarFinal()
{
	if (bEnding) return;
	bEnding = true; bFinMostrado = true; bContinuado = true;
	if (Interaccion) Interaccion->Finalizar();
	TRealFinal = TRealContinuar = FPlatformTime::Seconds();
	if (AudioMusica) AudioMusica->FadeOut(FundidoSalida, 0.f);
	TSharedPtr<SBorder> Fondo;
	Salida = SNew(SOverlay)
		+ SOverlay::Slot()
		[ SAssignNew(Fondo, SBorder).BorderImage(&GBrushBlanco).BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.f)).Padding(0) ];
	Salida->SetVisibility(EVisibility::HitTestInvisible);
	SalidaFondo = Fondo;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(Salida.ToSharedRef(), 200);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) { PC->SetIgnoreLookInput(true); PC->bShowMouseCursor = false; }
	UE_LOG(LogATM, Display, TEXT("ATM fin de la escena: fundido a negro"));
}

// ======================================================================== vida de los personajes
// La secuencia sigue animando la malla original (oculta). Cada personaje muestra una copia que toma esa pose y le suma
// mirada (ojos -> cabeza -> torso), parpadeos irregulares, respiracion, cambios de postura, quietud en los idles y
// fundidos cortos donde la secuencia cambiaba de animacion de golpe.
namespace ATMVida
{
	enum EEstado { Sent, SentOf, OfEsc, OfHabla, Camina, Gira, Parado, Accion, Puerta, Llama, Hablar };
	static void Muelle(float& X, float& V, float Obj, float W, float Dt)
	{
		const float Y = X - Obj, E = FMath::Exp(-W * Dt), J = (V + W * Y) * Dt;
		X = Obj + (Y + J) * E; V = (V - W * J) * E;
	}
	static float Peso(int32 E)
	{
		switch (E) { case Sent: return 0.9f; case SentOf: return 0.85f; case OfEsc: return 0.9f; case OfHabla: return 0.8f; case Camina: return 0.35f;
		case Gira: return 0.3f; case Parado: return 0.75f; case Puerta: return 0.4f; case Llama: return 0.6f; case Hablar: return 0.8f; default: return 0.25f; }
	}
	static float Calma(int32 E)
	{
		switch (E) { case Sent: return 0.7f; case SentOf: return 0.6f; case OfEsc: return 0.55f; case OfHabla: return 0.25f; case Parado: return 0.5f; case Hablar: return 0.3f; default: return 0.f; }
	}
	static bool EsQuieto(int32 E) { return E == Sent || E == SentOf || E == OfEsc || E == OfHabla || E == Parado || E == Hablar; }
}

FVector AATMDirector::OjosDe(const FATMVidaPj& P) const
{
	USkeletalMeshComponent* C = P.Visible.IsValid() ? P.Visible.Get() : P.Fuente.Get();
	if (!C) return FVector::ZeroVector;
	return (C->GetSocketLocation(TEXT("Bip01-LEye")) + C->GetSocketLocation(TEXT("Bip01-REye"))) * 0.5f;
}

int32 AATMDirector::EstadoDe(const FATMVidaPj& P, float Ts) const
{
	using namespace ATMVida;
	int32 Mejor = INDEX_NONE;
	for (int32 k : P.Segs) if (SegT0[k] <= Ts && Ts < SegT1[k] && (Mejor == INDEX_NONE || SegT0[k] > SegT0[Mejor])) Mejor = k;
	if (Mejor == INDEX_NONE) return P.bEntrevistador ? SentOf : Sent;
	const FString N = SegAnim[Mejor].ToString();
	if (N == TEXT("Sentado_Idle")) return P.bEntrevistador ? SentOf : Sent;
	if (N == TEXT("SentadoOf_Idle")) return OfEsc;
	if (N == TEXT("SentadoOf_Conversa") || N == TEXT("Conversa")) return OfHabla;
	if (N == TEXT("Caminar")) return Camina;
	if (N == TEXT("Girar")) return Gira;
	if (N == TEXT("Parado_Idle")) return Parado;
	if (N == TEXT("Abrir_Puerta") || N == TEXT("Cerrar_Puerta")) return Puerta;
	if (N == TEXT("Llamar") || N == TEXT("Invitar")) return Llama;
	if (N == TEXT("Hablar")) return Hablar;
	return Accion;
}

void AATMDirector::PrepararVida()
{
	Vida.Reset(); IEntrevistador = -1;
	for (int32 i = 0; i < Personajes.Num(); ++i)
	{
		ASkeletalMeshActor* A = Personajes[i];
		USkeletalMeshComponent* C0 = A ? A->GetSkeletalMeshComponent() : nullptr;
		if (!C0 || !C0->GetSkeletalMeshAsset()) continue;
		FATMVidaPj P;
		P.Actor = A; P.Fuente = C0;
		P.bEntrevistador = A->GetName().Contains(TEXT("RB_M03")) || A->GetActorNameOrLabel().Contains(TEXT("RB_M03"));
		P.R.Initialize(1234 + 97 * i);
		for (int32 k = 0; k < SegActor.Num(); ++k)
			if (SegActor[k] == i && SegAnim.IsValidIndex(k) && SegT0.IsValidIndex(k) && SegT1.IsValidIndex(k)) P.Segs.Add(k);

		// frente de la cara en la pose de referencia (misma convencion que la capa de animacion)
		const FReferenceSkeleton& RS = C0->GetSkeletalMeshAsset()->GetRefSkeleton();
		const int32 IH = RS.FindBoneIndex(TEXT("Bip01-Head")), IL = RS.FindBoneIndex(TEXT("Bip01-LEye")), IR = RS.FindBoneIndex(TEXT("Bip01-REye"));
		if (IH != INDEX_NONE && IL != INDEX_NONE && IR != INDEX_NONE)
		{
			FVector F = (FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, IL).GetLocation() + FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, IR).GetLocation()) * 0.5f
				- FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, IH).GetLocation();
			F.Z = 0.f;
			if (F.Normalize()) { P.FrenteC = F; P.LadoC = FVector::CrossProduct(F, FVector::UpVector).GetSafeNormal(); }
		}
		// caracter: cada uno con su ritmo, cuanto gira la cabeza y su asimetria
		P.Frac = P.R.FRandRange(0.55f, 0.9f);
		P.EspMin = P.R.FRandRange(4.5f, 7.f); P.EspMax = P.EspMin + P.R.FRandRange(4.f, 6.f);
		P.WCabeza = P.R.FRandRange(6.f, 9.f);
		P.Ladeo0 = P.R.FRandRange(-2.5f, 2.5f);
		P.RespFreq = P.R.FRandRange(0.21f, 0.29f); P.RespFase = P.R.FRandRange(0.f, 6.28f);
		P.Retraso = P.R.FRandRange(0.12f, 0.55f);
		P.Reposo = FVector(P.R.FRandRange(200.f, 280.f), P.R.FRandRange(-45.f, 45.f), P.R.FRandRange(-95.f, -55.f));
		P.TProxParp = P.R.FRandRange(0.5f, 4.f); P.TProxVistazo = P.R.FRandRange(2.f, 9.f); P.TProxPostura = P.R.FRandRange(4.f, 15.f);
		P.TProxCabeceo = P.R.FRandRange(2.f, 5.f);
		P.FracAhora = P.Frac;
		P.TProxRuta = 0.f;

		// copia visible: misma malla y materiales, pegada a la original, anima despues de ella
		USkeletalMeshComponent* C1 = NewObject<USkeletalMeshComponent>(A, *FString::Printf(TEXT("ATM_Vida_%d"), i));
		C1->SetSkeletalMesh(C0->GetSkeletalMeshAsset());
		for (int32 m = 0; m < C0->GetNumMaterials(); ++m) C1->SetMaterial(m, C0->GetMaterial(m));
		C1->SetupAttachment(C0);
		C1->SetRelativeTransform(FTransform::Identity);
		C1->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C1->CastShadow = C0->CastShadow; C1->bCastDynamicShadow = C0->bCastDynamicShadow;
		C1->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		C1->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		C1->SetAnimInstanceClass(UATMTrabAnim::StaticClass());
		C1->AddTickPrerequisiteComponent(C0);
		C1->RegisterComponent();
		A->AddInstanceComponent(C1);
		UATMTrabAnim* AI = Cast<UATMTrabAnim>(C1->GetAnimInstance());
		if (!AI) { C1->DestroyComponent(); continue; }
		AI->Fuente = C0;
		C0->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		C0->SetVisibility(false, false);
		P.Visible = C1; P.Anim = AI;
		// andar: variaciones humanas pequenas (paso, braceo, postura, pelvis, ritmo de arranque y frenado)
		{
			FATMAndarCaracter& K = AI->Datos.Car;
			FRandomStream RW(4321 + 131 * i);
			K.Semilla = 77 + 13 * i;
			K.Zancada = RW.FRandRange(0.9f, 1.08f);
			K.Brazos = RW.FRandRange(8.f, 19.f);
			K.AsimBrazo = RW.FRandRange(0.82f, 1.18f);
			K.Codo = RW.FRandRange(9.f, 22.f);
			K.Inclina = RW.FRandRange(0.5f, 3.5f);
			K.Encorvado = RW.FRand() < 0.35f ? RW.FRandRange(2.f, 5.f) : RW.FRandRange(0.f, 1.5f);
			K.GiroPelvis = RW.FRandRange(3.f, 5.5f);
			K.CaidaPelvis = RW.FRandRange(1.4f, 3.f);
			K.Rebote = RW.FRandRange(0.7f, 1.3f);
			K.Vaiven = RW.FRandRange(1.1f, 2.3f);
			K.Punta = RW.FRandRange(3.f, 10.f);
			K.Ancho = RW.FRandRange(0.78f, 0.95f);
			K.Despeje = RW.FRandRange(4.5f, 6.8f);
			K.RetrasoBrazo = RW.FRandRange(0.06f, 0.13f);
			K.Talon = RW.FRandRange(10.f, 16.f);
			K.Despegue = RW.FRandRange(17.f, 26.f);
			AI->Arranque = RW.FRandRange(0.5f, 0.75f);
			AI->Frenado = RW.FRandRange(0.6f, 0.9f);
			if (Secuencia) AI->Reproductor = Secuencia->GetSequencePlayer();
		}
		if (P.bEntrevistador) IEntrevistador = Vida.Num();
		Vida.Add(MoveTemp(P));
	}
	UE_LOG(LogATM, Display, TEXT("ATM vida: %d personajes (entrevistador %d), %d tramos"), Vida.Num(), IEntrevistador, SegT0.Num());
}

// trayectoria del personaje en la secuencia (solo lectura) y tramos de caminata / giro
void AATMDirector::PrepararRuta(FATMVidaPj& P)
{
	UATMTrabAnim* AI = P.Anim.Get();
	ASkeletalMeshActor* A = P.Actor.Get();
	if (!AI || !A || !Secuencia || !Secuencia->GetSequencePlayer()) return;
	ULevelSequence* LS = Cast<ULevelSequence>(Secuencia->GetSequence());
	UMovieScene* MS = LS ? LS->GetMovieScene() : nullptr;
	if (!MS) return;
	UMovieScene3DTransformSection* Sec = nullptr;
	for (const FMovieSceneObjectBindingID& Id : Secuencia->GetSequencePlayer()->GetObjectBindings(A))
	{
		if (UMovieScene3DTransformTrack* Tr = MS->FindTrack<UMovieScene3DTransformTrack>(Id.GetGuid()))
			for (UMovieSceneSection* S : Tr->GetAllSections()) if (UMovieScene3DTransformSection* TS = Cast<UMovieScene3DTransformSection>(S)) { Sec = TS; break; }
		if (Sec) break;
	}
	if (!Sec) return;
	AI->Pista = Sec; AI->ResTick = MS->GetTickResolution(); AI->Reproductor = Secuencia->GetSequencePlayer();
	// tramos: cada seccion de Caminar / Girar dura hasta que empieza la siguiente animacion
	TArray<int32> Ord = P.Segs;
	Ord.Sort([this](int32 x, int32 y) { return SegT0[x] < SegT0[y]; });
	TArray<FVector2D> Cam, Gir;
	for (int32 n = 0; n < Ord.Num(); ++n)
	{
		const int32 k = Ord[n];
		const bool bCam = SegAnim[k] == FName(TEXT("Caminar")), bGir = SegAnim[k] == FName(TEXT("Girar"));
		if (!bCam && !bGir) continue;
		float Fin = SegT1[k];
		for (int32 m = n + 1; m < Ord.Num(); ++m) if (SegT0[Ord[m]] > SegT0[k] + 0.01f) { Fin = FMath::Min(Fin, SegT0[Ord[m]]); break; }
		(bCam ? Cam : Gir).Add(FVector2D(SegT0[k], Fin));
	}
	AI->PrepararTramos(Cam, Gir);
	P.VentanasAndar = Cam; P.VentanasAndar.Append(Gir);
	P.bRutaLista = true;
	UE_LOG(LogATM, Display, TEXT("ATM andar: %s tramos caminata %d giros %d"), *A->GetActorNameOrLabel(), Cam.Num(), Gir.Num());
}

void AATMDirector::ActualizarVida(float Ts, float Dt)
{
	using namespace ATMVida;
	if (Vida.Num() == 0) return;
	Dt = FMath::Clamp(Dt, 0.001f, 0.1f);
	if (TVidaAnterior >= 0.f && FMath::Abs(Ts - TVidaAnterior) > 1.f)       // salto de tiempo: se reinician los relojes
		for (FATMVidaPj& P : Vida) { P.TProxParp = Ts + 1.f; P.TProxVistazo = Ts + 2.f; P.TVistazoFin = -1.f; P.Vistazo = -1; P.TProxPostura = Ts + 5.f; P.Evento = -1; }
	TVidaAnterior = Ts;
	const float Tm = Ts + 0.04f;                                          // el estado se anticipa un cuadro (fundido a tiempo)

	// estados y posiciones de todos
	TArray<int32> Est; TArray<FVector> Ojos;
	for (FATMVidaPj& P : Vida) { Est.Add(EstadoDe(P, Tm)); Ojos.Add(OjosDe(P)); }
	const FVector Participante = CamaraOjos ? CamaraOjos->GetActorLocation() : FVector(-130.f, -150.f, 120.f);
	auto EnOficina = [this](const FVector& V) { return V.Y < LimiteOficinaY; };

	// candidato al que llama el entrevistador: el proximo que se levanta
	int32 Llamado = -1; float MejorT = 1e9f;
	for (int32 j = 0; j < Vida.Num(); ++j)
	{
		if (j == IEntrevistador) continue;
		for (int32 k : Vida[j].Segs)
			if (SegAnim[k] == FName(TEXT("Levantarse")) && SegT0[k] > Ts - 1.5f && SegT0[k] < MejorT) { MejorT = SegT0[k]; Llamado = j; }
	}
	if (MejorT - Ts > 14.f) Llamado = -1;

	// conversacion en la oficina: turnos de habla
	int32 Candidato = -1;
	if (IEntrevistador >= 0 && (Est[IEntrevistador] == OfHabla || Est[IEntrevistador] == SentOf))
		for (int32 j = 0; j < Vida.Num(); ++j) if (j != IEntrevistador && (Est[j] == OfEsc || Est[j] == OfHabla) && EnOficina(Ojos[j])) Candidato = j;
	if (Candidato >= 0)
	{
		if (Ts >= TProxTurno || TProxTurno - Ts > 10.f)
		{
			TurnoHabla = 1 - TurnoHabla;
			FATMVidaPj& E = Vida[IEntrevistador];
			const bool bCandHabla = Est[Candidato] == OfHabla;
			TProxTurno = Ts + (TurnoHabla == 0 ? E.R.FRandRange(2.f, 4.f) : (bCandHabla ? E.R.FRandRange(4.f, 7.f) : E.R.FRandRange(3.f, 6.f)));
		}
	}

	for (int32 i = 0; i < Vida.Num(); ++i)
	{
		FATMVidaPj& P = Vida[i];
		USkeletalMeshComponent* C0 = P.Fuente.Get();
		UATMTrabAnim* AI = P.Anim.Get();
		if (!C0 || !AI) continue;
		if (!P.bRutaLista && bComenzado && Ts > 0.05f && Ts >= P.TProxRuta) { P.TProxRuta = Ts + 1.f; PrepararRuta(P); }
		const int32 E = Est[i];
		if (E != P.Estado)
		{
			const bool bAntesQuieto = P.Estado >= 0 && EsQuieto(P.Estado);
			P.Mezcla = E == Gira ? 0.18f : (EsQuieto(E) ? 0.32f : (bAntesQuieto ? 0.22f : 0.2f));   // entrar a una accion: corto; volver al idle: un poco mas largo
			P.Estado = E; P.TEstado = Ts;
			P.Vistazo = -1; P.TVistazoFin = -1.f;
		}
		const FQuat QC = P.Visible.IsValid() ? P.Visible->GetComponentQuat() : C0->GetComponentQuat();
		const FVector Fw = QC.RotateVector(P.FrenteC), Lt = QC.RotateVector(P.LadoC);
		const FVector O = Ojos[i];
		FVector Mira = O + Fw * P.Reposo.X + Lt * P.Reposo.Y + FVector(0.f, 0.f, P.Reposo.Z);
		float Frac = P.Frac;
		bool bHablo = false, bEscucho = false, bCaraACara = false;

		// vistazos breves en los momentos de espera (75-85% del tiempo quieto)
		auto Vistazos = [&](bool bOficina)
		{
			if (P.Vistazo < 0 && Ts >= P.TProxVistazo)
			{
				const float r = P.R.FRand();
				P.Vistazo = r < 0.3f ? 0 : r < 0.5f ? 1 : r < 0.62f ? 2 : r < 0.85f ? 3 : 4;
				if (bOficina && P.Vistazo >= 2) P.Vistazo = P.R.FRand() < 0.5f ? 0 : 1;
				P.TVistazoFin = Ts + P.R.FRandRange(1.2f, 3.2f);
				switch (P.Vistazo)
				{
				case 0: P.VistazoP = O + Fw * 70.f + Lt * P.R.FRandRange(-25.f, 25.f) - FVector(0.f, 0.f, 70.f); break;     // regazo / manos
				case 1: P.VistazoP = bOficina ? O + Fw * 90.f + Lt * P.R.FRandRange(-60.f, 60.f) - FVector(0.f, 0.f, 45.f)   // escritorio
				                              : PuertaOficina + FVector(P.R.FRandRange(-20.f, 20.f), 0.f, P.R.FRandRange(-20.f, 20.f)); break;
				case 2: P.VistazoP = Participante; break;
				case 3: P.VistazoP = PuertaEntrada; break;
				default: P.VistazoP = O + Fw * 300.f + Lt * P.R.FRandRange(-250.f, 250.f) + FVector(0.f, 0.f, P.R.FRandRange(-30.f, 20.f)); break;
				}
				if (P.Vistazo == 3)        // vecino mas cercano en vez de la puerta de entrada, si hay
				{
					float Mejor = 260.f;
					for (int32 j = 0; j < Vida.Num(); ++j) if (j != i && FVector::Dist(Ojos[j], O) < Mejor && !EnOficina(Ojos[j])) { Mejor = FVector::Dist(Ojos[j], O); P.VistazoP = Ojos[j]; }
				}
			}
			if (P.Vistazo >= 0 && Ts > P.TVistazoFin) { P.Vistazo = -1; P.TProxVistazo = Ts + P.R.FRandRange(P.EspMin, P.EspMax); }
			if (P.Vistazo >= 0) Mira = P.VistazoP;
		};

		switch (E)
		{
		case Puerta: Mira = O + Fw * 80.f - FVector(0.f, 0.f, 20.f); Frac = 0.8f; break;
		case Llama: Mira = Llamado >= 0 ? Ojos[Llamado] : Participante; Frac = 0.85f; bCaraACara = true; break;
		case Hablar:
			// v19: quien le habla al participante no lo mira fijo todo el tiempo: cada tanto baja un momento la vista
			// (escritorio / papeles) y vuelve; breve y con sentido, nunca a un punto al azar
			Mira = Participante; Frac = 0.8f; bHablo = true; bCaraACara = true;
			if (P.Vistazo < 0 && Ts >= P.TProxVistazo && Ts - P.TEstado > 1.2f)
			{
				P.Vistazo = 0; P.TVistazoFin = Ts + P.R.FRandRange(0.6f, 1.3f);
				P.VistazoP = O + Fw * 85.f + Lt * P.R.FRandRange(-30.f, 30.f) - FVector(0.f, 0.f, 60.f);
			}
			if (P.Vistazo >= 0 && Ts > P.TVistazoFin) { P.Vistazo = -1; P.TProxVistazo = Ts + P.R.FRandRange(2.6f, 5.5f); }
			if (P.Vistazo >= 0) { Mira = P.VistazoP; bCaraACara = false; }
			break;
		case Camina: case Gira: case Accion:
			Mira = O + Fw * 320.f - FVector(0.f, 0.f, 45.f);
			if (i == Llamado && IEntrevistador >= 0 && (Est[IEntrevistador] == Llama || Est[IEntrevistador] == Parado) && !EnOficina(Ojos[IEntrevistador])) { Mira = Ojos[IEntrevistador]; bCaraACara = true; }
			break;
		case OfEsc: case OfHabla: case SentOf:
			if (Candidato >= 0 && (i == Candidato || i == IEntrevistador))
			{
				const int32 Otro = i == Candidato ? IEntrevistador : Candidato;
				const bool bMiTurno = (i == IEntrevistador) == (TurnoHabla == 0);
				bHablo = bMiTurno && E == OfHabla; bEscucho = !bMiTurno;
				Mira = Ojos[Otro]; bCaraACara = true;
				if (bMiTurno || i == IEntrevistador)       // quien habla (o el entrevistador anotando) aparta la mirada a ratos
				{
					const float Viejo = P.EspMin; P.EspMin = 1.5f; const float ViejoM = P.EspMax; P.EspMax = 4.f;
					Vistazos(true);
					P.EspMin = Viejo; P.EspMax = ViejoM;
					if (P.Vistazo >= 0) bCaraACara = false;
				}
			}
			else { Mira = O + Fw * 120.f - FVector(0.f, 0.f, 55.f); Vistazos(true); }
			break;
		default:   // sentados esperando o parados: reaccionan a lo que pasa, y si no, vistazos
		{
			int32 Clave = -1; FVector Punto = FVector::ZeroVector;
			if (IEntrevistador >= 0 && i != IEntrevistador && !EnOficina(Ojos[IEntrevistador]) && Est[IEntrevistador] != SentOf) { Clave = IEntrevistador; Punto = Ojos[IEntrevistador]; }
			else
			{
				float Mejor = 380.f;
				for (int32 j = 0; j < Vida.Num(); ++j)
					if (j != i && (Est[j] == Camina || Est[j] == Accion) && !EnOficina(Ojos[j]) && FVector::Dist(Ojos[j], O) < Mejor) { Mejor = FVector::Dist(Ojos[j], O); Clave = j; Punto = Ojos[j]; }
				if (Clave < 0 && Ts < TSentado + 0.5f) { Clave = 100; Punto = Participante; }
			}
			if (Clave != P.Evento)
			{
				P.Evento = Clave;
				const float Prob = Clave == IEntrevistador ? (i == Llamado ? 1.f : 0.88f) : (Clave == 100 ? 0.55f : 0.75f);
				P.bEventoActivo = Clave >= 0 && P.R.FRand() < Prob;
				P.TEventoIni = Ts + P.Retraso * P.R.FRandRange(0.6f, 1.5f);
				P.TEventoFin = P.TEventoIni + (Clave == IEntrevistador ? 1000.f : P.R.FRandRange(1.4f, 3.4f));
				P.bEventoOjos = i != Llamado && P.R.FRand() < 0.25f;
			}
			if (P.Evento >= 0 && P.bEventoActivo && Ts >= P.TEventoIni && Ts <= P.TEventoFin)
			{
				Mira = Punto; Frac = P.bEventoOjos ? 0.2f : (i == Llamado ? 0.9f : P.Frac);
				P.Vistazo = -1;
				if (Ts > P.TEventoFin - 0.05f) P.TProxVistazo = Ts + P.R.FRandRange(P.EspMin, P.EspMax);
			}
			else Vistazos(false);
			break;
		}
		}

		// micro desvios de los ojos (sacadas)
		if (Ts >= P.TProxSacada)
		{
			const float A = bCaraACara ? 0.8f : 1.6f;
			P.Sacada = FVector2D(P.R.FRandRange(-A, A), P.R.FRandRange(-A, A) * 0.6f);
			P.TProxSacada = Ts + P.R.FRandRange(0.35f, 1.4f);
		}

		// direccion de mirada en el espacio del componente (misma convencion que ATMTrabVida)
		const FVector Dc = QC.UnrotateVector((Mira - O).GetSafeNormal());
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Dc, P.LadoC), FVector::DotProduct(Dc, P.FrenteC)));
		const float Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Dc.Z, -1.f, 1.f)));
		if (FMath::Abs(FMath::FindDeltaAngleDegrees(P.UltYaw, Yaw)) > 25.f && P.ParpT < -0.5f && P.R.FRand() < 0.5f) P.ParpT = 0.f;  // parpadeo al cambiar de foco
		P.UltYaw = Yaw; P.UltPitch = Pitch;
		P.FracAhora = FMath::FInterpTo(P.FracAhora, Frac, Dt, 4.f);
		const float HYo = FMath::Clamp(P.FracAhora * Yaw, -45.f, 45.f);
		const float HPo = FMath::Clamp(P.FracAhora * Pitch, -15.f, 15.f);
		// v19: el torso acompana de a poco (sin escalon): empieza a ayudar desde ~35 grados y nunca de golpe
		const float To = FMath::Sign(Yaw) * FMath::Clamp((FMath::Abs(Yaw) - 35.f) * 0.45f, 0.f, 16.f) * FMath::SmoothStep(0.25f, 0.55f, P.FracAhora);
		Muelle(P.EY, P.EYv, FMath::Clamp(Yaw, -70.f, 70.f) + P.Sacada.X, 30.f, Dt);      // los ojos llegan primero
		Muelle(P.EP, P.EPv, FMath::Clamp(Pitch, -40.f, 30.f) + P.Sacada.Y, 30.f, Dt);
		Muelle(P.HY, P.HYv, HYo, P.WCabeza, Dt);                                          // la cabeza despues
		Muelle(P.HP, P.HPv, HPo, P.WCabeza, Dt);
		P.HYv = FMath::Clamp(P.HYv, -200.f, 200.f); P.HPv = FMath::Clamp(P.HPv, -120.f, 120.f);   // v19: sin giros de cabeza de 0.1 s
		Muelle(P.TorsoS, P.TorsoV, To, 4.f, Dt);                                          // el torso solo si hace falta

		P.Peso = FMath::FInterpTo(P.Peso, ATMVida::Peso(E), Dt, 3.f);
		P.Calma = FMath::FInterpTo(P.Calma, ATMVida::Calma(E), Dt, 2.f);

		// postura: pequenos acomodos cada tanto
		if (EsQuieto(E) && Ts >= P.TProxPostura)
		{
			P.PosturaObj = FVector(P.R.FRandRange(-3.f, 3.f), P.R.FRandRange(-2.f, 2.f), P.R.FRandRange(-2.5f, 2.5f));
			P.TProxPostura = Ts + P.R.FRandRange(12.f, 26.f);
		}
		if (!EsQuieto(E)) P.PosturaObj = FVector::ZeroVector;
		P.Postura = FMath::Lerp(P.Postura, P.PosturaObj, 1.f - FMath::Exp(-Dt / 1.1f));

		// parpadeo irregular (a veces doble)
		if (Ts >= P.TProxParp && P.ParpT < -0.5f) { P.ParpT = 0.f; P.bDoble = P.R.FRand() < 0.15f; P.TProxParp = Ts + P.R.FRandRange(2.5f, 7.f); }
		float Parp = 0.f;
		if (P.ParpT > -0.5f)
		{
			P.ParpT += Dt;
			const float t = P.ParpT;
			if (t >= 0.f) Parp = t < 0.07f ? t / 0.07f : t < 0.12f ? 1.f : FMath::Max(0.f, 1.f - (t - 0.12f) / 0.12f);
			if (t > 0.24f) { if (P.bDoble) { P.bDoble = false; P.ParpT = -0.1f; } else P.ParpT = -1.f; }
		}

		// asentir al escuchar
		if (bEscucho && Ts >= P.TProxCabeceo && P.CabeceoT < 0.f) { P.CabeceoT = 0.f; P.TProxCabeceo = Ts + P.R.FRandRange(2.2f, 5.f); }
		float Cab = 0.f;
		if (P.CabeceoT >= 0.f) { P.CabeceoT += Dt; Cab = 3.5f * FMath::Sin(PI * FMath::Min(P.CabeceoT / 0.6f, 1.f)); if (P.CabeceoT > 0.6f) P.CabeceoT = -1.f; }

		// mandibula al hablar (silabas irregulares con pausas)
		float MandObj = 0.f;
		if (bHablo)
		{
			const float s1 = 0.5f + 0.5f * FMath::Sin(2.f * PI * 5.1f * Ts + P.RespFase), s2 = 0.6f + 0.4f * FMath::Sin(2.f * PI * 1.3f * Ts + 2.f * P.RespFase);
			const float Pausa = FMath::Sin(2.f * PI * 0.37f * Ts + P.RespFase) > -0.55f ? 1.f : 0.f;
			MandObj = 7.f * s1 * s2 * Pausa;
		}
		P.Mand = FMath::FInterpTo(P.Mand, MandObj, Dt, 16.f);

		FATMTrabDatos& D = AI->Datos;
		// andar: mientras camina o gira (con un cuadro de anticipacion)
		float bAnda = 0.f;
		for (const FVector2D& W : P.VentanasAndar) if (Tm >= W.X && Tm < W.Y) { bAnda = 1.f; break; }
		if (P.VentanasAndar.Num() == 0 && (E == Camina || E == Gira)) bAnda = 1.f;
		D.Andar = bAnda;
		// al ser llamado: el cuerpo se prepara (peso adelante) justo antes de levantarse
		D.Previa = (i == Llamado && MejorT - Ts > -0.1f && MejorT - Ts < 0.9f) ? 1.f : 0.f;
		D.CabezaYaw = P.HY; D.CabezaPitch = P.HP; D.OjoYaw = P.EY; D.OjoPitch = P.EP; D.Torso = P.TorsoS;
		D.PesoMirada = P.Peso; D.Calma = P.Calma; D.Postura = P.Postura;
		D.Respira = FMath::Sin(2.f * PI * P.RespFreq * Ts + P.RespFase + 0.4f * FMath::Sin(0.31f * Ts + P.RespFase)) * 1.3f;
		D.Cabeceo = Cab; D.Ladeo = P.Ladeo0 + 1.2f * FMath::Sin(0.13f * Ts + P.RespFase) + (bEscucho ? 1.5f : 0.f);
		D.Parpadeo = PruebaParpadeo >= 0.f ? PruebaParpadeo : Parp; D.ParpSup = ParpSupGrados; D.ParpInf = ParpInfGrados; D.Mandibula = P.Mand; D.Mezcla = P.Mezcla;
		// v22: cuanto queda la pelvis de la animacion por encima de lo que tiene abajo (asiento), para apoyarla de verdad
		D.bHabla = bHablo;
		D.GapAsiento = -1.f;
		if (USkeletalMeshComponent* F = P.Fuente.Get())
		{
			const FVector Pel = F->GetSocketLocation(TEXT("Bip01-Pelvis"));
			FCollisionQueryParams Q(SCENE_QUERY_STAT(ATMAsiento), true);
			if (P.Actor.IsValid()) Q.AddIgnoredActor(P.Actor.Get());
			if (CuerpoCabeza) Q.AddIgnoredActor(CuerpoCabeza);
			FHitResult H;
			if (GetWorld()->LineTraceSingleByChannel(H, Pel + FVector(0, 0, 5), Pel - FVector(0, 0, 40), ECC_Visibility, Q) && H.GetActor()
				&& H.GetActor()->GetActorNameOrLabel().Contains(TEXT("SILLA"), ESearchCase::IgnoreCase))
				D.GapAsiento = Pel.Z - H.ImpactPoint.Z;
		}
	}
}

// ======================================================================== diagnostico de la caminata (apagado por defecto)
void AATMDirector::Diagnostico(float Ts, float Dt)
{
	const int32 Modo = CVarATMDiag.GetValueOnGameThread();
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return;
	if (Modo <= 0)
	{
		if (CamDiag && PC->GetViewTarget() == CamDiag && CamaraOjos) PC->SetViewTargetWithBlend(CamaraOjos, 0.f);
		return;
	}
	auto Anda = [Ts](const FATMVidaPj& P) { for (const FVector2D& W : P.VentanasAndar) if (Ts >= W.X - 0.6f && Ts < W.Y + 1.2f) return true; return false; };
	if (IDiag < 0 || !Vida.IsValidIndex(IDiag) || !Anda(Vida[IDiag]))
	{
		int32 Nuevo = -1;
		for (int32 i = 0; i < Vida.Num(); ++i) if ((Modo >= 2 || i != IEntrevistador) && Vida[i].Visible.IsValid() && Anda(Vida[i])) { Nuevo = i; break; }
		if (Nuevo >= 0 && Nuevo != IDiag) { IDiag = Nuevo; CamDiagPos = FVector::ZeroVector; }
	}
	if (!Vida.IsValidIndex(IDiag)) return;
	USkeletalMeshComponent* V = Vida[IDiag].Visible.Get();
	if (!V) return;
	if (!CamDiag)
	{
		FActorSpawnParameters SP; SP.ObjectFlags |= RF_Transient;
		CamDiag = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, SP);
		if (CamDiag) { CamDiag->GetCameraComponent()->SetFieldOfView(70.f); CamDiag->GetCameraComponent()->SetConstraintAspectRatio(false); }
	}
	if (!CamDiag) return;
	const FVector Pel = V->GetSocketLocation(TEXT("Bip01-Pelvis"));
	FVector Fw = V->GetComponentQuat().RotateVector(Vida[IDiag].FrenteC); Fw.Z = 0.f; Fw.Normalize();
	FVector Lado = FVector::CrossProduct(FVector::UpVector, Fw);
	if (CamaraOjos && FVector::DotProduct(Lado, CamaraOjos->GetActorLocation() - Pel) < 0.f) Lado = -Lado;   // del lado de la sala de espera
	const FVector Obj = FVector(Pel.X, Pel.Y, V->GetComponentLocation().Z) + Lado * 170.f + Fw * 60.f + FVector(0.f, 0.f, 150.f);
	CamDiagPos = CamDiagPos.IsZero() ? Obj : FMath::VInterpTo(CamDiagPos, Obj, Dt, 2.5f);
	CamDiag->SetActorLocation(CamDiagPos);
	CamDiag->SetActorRotation(((FVector(Pel.X, Pel.Y, V->GetComponentLocation().Z + 85.f)) - CamDiagPos).Rotation());
	if (PC->GetViewTarget() != CamDiag) PC->SetViewTargetWithBlend(CamDiag, 0.f);
	// registro: tiempo, personaje, raiz, pelvis, tobillos, puntas y angulo de rodillas
	auto L = [V](const TCHAR* B) { return V->GetSocketLocation(B); };
	const FVector R = V->GetComponentLocation();
	auto Rod = [&](const TCHAR* S)
	{
		const FVector H = L(*FString::Printf(TEXT("Bip01-%s-Thigh"), S)), K = L(*FString::Printf(TEXT("Bip01-%s-Calf"), S)), A = L(*FString::Printf(TEXT("Bip01-%s-Foot"), S));
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct((K - H).GetSafeNormal(), (A - K).GetSafeNormal()), -1.f, 1.f)));
	};
	const FVector AL = L(TEXT("Bip01-L-Foot")), AR = L(TEXT("Bip01-R-Foot")), TL = L(TEXT("Bip01-L-Toe0")), TR = L(TEXT("Bip01-R-Toe0"));
	Diag += FString::Printf(TEXT("%.3f,%d,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f\n"),
		Ts, IDiag, R.X, R.Y, Pel.Z - R.Z, AL.X, AL.Y, AL.Z - R.Z, AR.X, AR.Y, AR.Z - R.Z, TL.Z - R.Z, TR.Z - R.Z, Rod(TEXT("L")), Rod(TEXT("R")),
		FVector::DotProduct(Pel - R, Lado), V->GetComponentRotation().Yaw, Fw.X, Fw.Y, FVector::Dist2D(V->GetComponentLocation(), Vida[IDiag].Fuente.IsValid() ? Vida[IDiag].Fuente->GetComponentLocation() : R));
	if (Ts - TDiagGuardado > 4.f)
	{
		TDiagGuardado = Ts;
		FFileHelper::SaveStringToFile(TEXT("t,pj,rx,ry,pelz,alx,aly,alz,arx,ary,arz,tlz,trz,rodL,rodR,pelLat,yaw,fx,fy,desfase\n") + Diag,
			TEXT("C:/Users/pc/Documents/ATEMPORAL/Unreal_Export/Trabajo_v11/_diag.csv"));
	}
}

// ======================================================================== pasos
// solo suenan cuando el personaje camina, gira, se para o hace una accion de pie (sentados, nunca)
static bool PuedePisar(int32 Estado)
{
	using namespace ATMVida;
	return Estado == Camina || Estado == Gira || Estado == Parado || Estado == Puerta || Estado == Llama || Estado == Accion;
}
// Una pisada es un pie que venia moviendose en el aire y vuelve a apoyarse: suena en el lugar del pie, con su variante,
// volumen segun la velocidad del paso y un poco de altura de tono distinta cada vez.
void AATMDirector::Pisadas(USkeletalMeshComponent* C, FATMPisada& S, FRandomStream& R, float Ts, float Dt, bool bJugador, bool bActivo)
{
	static const FName Pies[2] = { FName(TEXT("Bip01-L-Foot")), FName(TEXT("Bip01-R-Foot")) };
	for (int32 k = 0; k < 2; ++k)
	{
		if (C->GetBoneIndex(Pies[k]) == INDEX_NONE) return;
		const FVector P = C->GetSocketLocation(Pies[k]);
		if (!S.bIni || FVector::Dist(P, S.Prev[k]) > 60.f)       // primer cuadro o salto de posicion
		{
			S.Prev[k] = P; S.Piso[k] = P.Z; S.Alto[k] = 0.f; S.VMax[k] = 0.f; S.PrevH[k] = 0.f;
			if (k == 1) S.bIni = true;
			continue;
		}
		S.Piso[k] = FMath::Min(S.Piso[k] + 1.5f * Dt, P.Z);       // el piso sigue al pie apoyado (sube muy lento)
		const float H = P.Z - S.Piso[k];
		const float VH = FVector::Dist2D(P, S.Prev[k]) / Dt;
		if (H > 2.f) { S.Alto[k] = FMath::Max(S.Alto[k], H); S.VMax[k] = FMath::Max(S.VMax[k], VH); }
		if (bActivo && H <= 2.f && S.PrevH[k] > 2.f && S.Alto[k] > 5.f && S.VMax[k] > 50.f && Ts - FMath::Max(S.TUlt[0], S.TUlt[1]) > 0.28f)
		{
			int32 i = R.RandRange(0, Pasos.Num() - 1);
			if (i == UltPaso && Pasos.Num() > 1) i = (i + 1) % Pasos.Num();
			UltPaso = i;
			if (USoundBase* Snd = Pasos[i])
			{
				const float Fuerza = FMath::Clamp(S.VMax[k] / 180.f, 0.6f, 1.f);
				const float Vol = (bJugador ? VolPasosJugador : VolPasos) * Fuerza * R.FRandRange(0.85f, 1.f);
				const FVector Donde(P.X, P.Y, S.Piso[k]);
				if (UAudioComponent* A = UGameplayStatics::SpawnSoundAtLocation(this, Snd, Donde, FRotator::ZeroRotator, Vol, R.FRandRange(0.93f, 1.07f), 0.f, AtenPasos))
				{
					// del otro lado de la pared de la oficina se oyen apagados
					const bool bOficina = P.Y < LimiteOficinaY;
					const FVector Oye = CamaraOjos ? CamaraOjos->GetActorLocation() : FVector::ZeroVector;
					if (bOficina != (Oye.Y < LimiteOficinaY)) { A->SetLowPassFilterEnabled(true); A->SetLowPassFilterFrequency(FiltroOficina); A->SetVolumeMultiplier(Vol * 0.55f); }
				}
				++NumPasos;
			}
			S.TUlt[k] = Ts; S.Alto[k] = 0.f; S.VMax[k] = 0.f;
		}
		if (!bActivo) { S.Alto[k] = 0.f; S.VMax[k] = 0.f; }
		S.PrevH[k] = H; S.Prev[k] = P;
	}
}

// ======================================================================== puertas
// Las hojas las mueve la secuencia: se compara su giro con la posicion cerrada (la del nivel) y suenan el picaporte al
// empezar a abrir, la hoja al empezar a cerrar y el golpe con el pestillo cuando termina de cerrar.
void AATMDirector::Sonar(const TArray<TObjectPtr<USoundBase>>& Lista, const FVector& Donde, float Vol)
{
	if (Lista.Num() == 0) return;
	USoundBase* S = Lista[RPasos.RandRange(0, Lista.Num() - 1)];
	if (S) UGameplayStatics::PlaySoundAtLocation(this, S, Donde, FRotator::ZeroRotator, Vol, RPasos.FRandRange(0.96f, 1.04f), 0.f, AtenPasos);
}

void AATMDirector::SonidoPuertas(float Dt)
{
	if (PuertaEst.Num() != Puertas.Num()) PuertaEst.SetNum(Puertas.Num());
	for (int32 i = 0; i < Puertas.Num(); ++i)
	{
		AActor* A = Puertas[i];
		if (!A) continue;
		FATMPuertaSon& E = PuertaEst[i];
		const FQuat Q = A->GetActorQuat();
		if (!E.bIni) { E.Cerrada = Q; E.Ang = 0.f; E.bIni = true; continue; }
		const float Ang = FMath::RadiansToDegrees(Q.AngularDistance(E.Cerrada));
		const float Vel = (Ang - E.Ang) / Dt;
		FVector Centro, Ext; A->GetActorBounds(false, Centro, Ext);
		if (E.Ang < 0.5f && Ang >= 0.5f) Sonar(PuertaAbrir, Centro, VolPuerta);                                   // se abre
		if (!E.bCerrarSonado && Ang > 10.f && Vel < -20.f) { Sonar(PuertaCerrar, Centro, VolPuerta * 0.6f); E.bCerrarSonado = true; }   // se empieza a cerrar
		if (Vel > 5.f) E.bCerrarSonado = false;
		if (E.Ang >= 0.6f && Ang < 0.6f) { Sonar(PuertaCierre, Centro, VolPuerta); E.bCerrarSonado = false; }      // termina de cerrar
		E.Ang = Ang;
	}
}

// ======================================================================== interacciones de entorno (v15)
void AATMDirector::PrepararInteracciones(APlayerController* PC)
{
	if (!bInteracciones || !PC || !CamaraOjos) return;
	Interaccion = NewObject<UATMInteraccion>(this, TEXT("ATM_Interaccion"));
	Interaccion->MatResalte = MatResalte; Interaccion->MatPagina = MatPagina; Interaccion->MallaPlano = MallaPlano;
	for (const FATMInteractivoCfg& Cfg : Interactivos)
	{
		AActor* A = Cfg.Actor;
		if (!A) continue;
		UATMInteractivo* C = A->FindComponentByClass<UATMInteractivo>();
		if (!C)
		{
			C = NewObject<UATMInteractivo>(A, TEXT("ATM_Interactivo"));
			C->RegisterComponent();
			A->AddInstanceComponent(C);
		}
		C->Datos = Cfg.Datos; C->Acompanan = Cfg.Acompanan;
		if (A->GetRootComponent()) A->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		Interaccion->Registrar(C);
	}
	// cualquier otro actor al que se le haya agregado el componente en el editor
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		if (UATMInteractivo* C = It->FindComponentByClass<UATMInteractivo>()) Interaccion->Registrar(C);
	for (AActor* A : IgnorarTraza) Interaccion->IgnorarEnTraza(A);
	Interaccion->IgnorarEnTraza(CuerpoCabeza);
	Interaccion->IgnorarEnTraza(CamaraOjos);
	Interaccion->Iniciar(PC, CamaraOjos, FovOjos, FuenteMedia, FuenteBold);
	if (EnRodillas) EnRodillas->SetActorHiddenInGame(true);     // aparece sobre las rodillas al sentarse
}

void AATMDirector::PonerEnRodillas()
{
	bEnRodillas = true;
	USkeletalMeshComponent* C = CuerpoRodillas ? CuerpoRodillas->GetSkeletalMeshComponent() : nullptr;
	if (!C || !EnRodillas) return;
	const FVector CadD = C->GetSocketLocation(TEXT("Bip01-R-Thigh")), RodD = C->GetSocketLocation(TEXT("Bip01-R-Calf"));
	const FVector Cadera = FMath::Lerp((C->GetSocketLocation(TEXT("Bip01-L-Thigh")) + CadD) * 0.5f, CadD, RodillasLado);
	const FVector Rodilla = FMath::Lerp((C->GetSocketLocation(TEXT("Bip01-L-Calf")) + RodD) * 0.5f, RodD, RodillasLado);
	FVector Dir = Rodilla - Cadera;
	if (!Dir.Normalize()) return;
	const FVector Normal = (FVector::UpVector - Dir * FVector::DotProduct(FVector::UpVector, Dir)).GetSafeNormal();
	// la parte de arriba del papel (eje -Y local) mira hacia las rodillas, la cara hacia arriba
	FRotator R = FRotationMatrix::MakeFromYZ(-Dir, Normal).Rotator();
	const FQuat Giro(Normal, FMath::DegreesToRadians(RodillasGiro));
	const FVector Pos = FMath::Lerp(Cadera, Rodilla, RodillasFrac) + Normal * RodillasAlto;
	EnRodillas->SetActorTransform(FTransform(Giro * R.Quaternion(), Pos, EnRodillas->GetActorScale3D()), false, nullptr, ETeleportType::TeleportPhysics);
	EnRodillas->SetActorEnableCollision(false);
	EnRodillas->AttachToComponent(C, FAttachmentTransformRules::KeepWorldTransform, TEXT("Bip01-Pelvis"));
	EnRodillas->SetActorHiddenInGame(false);
	UE_LOG(LogATM, Display, TEXT("ATM papel sobre las rodillas en (%.1f, %.1f, %.1f)"), Pos.X, Pos.Y, Pos.Z);
}

// auditoria de animacion (atm.Prueba 3): la camara del jugador va mirando a cada personaje visible y saca capturas
void AATMDirector::PruebaAuditoria(float Ts)
{
	// modo 5: sigue solo a ATM_RB_M14 cuando se levanta (110-120 s), encuadre de cadera, foto cada 0.25 s
	if (CVarATMPrueba.GetValueOnGameThread() == 5)
	{
		if (!CamaraOjos || Ts < 110.f || Ts > 120.f) return;
		for (int32 i = 0; i < Vida.Num(); ++i)
			if (Vida[i].Actor.IsValid() && Vida[i].Actor->GetActorNameOrLabel() == TEXT("ATM_RB_M14"))
				if (USkeletalMeshComponent* V = Vida[i].Visible.IsValid() ? Vida[i].Visible.Get() : Vida[i].Fuente.Get())
				{
					PruebaMira = V->GetSocketLocation(TEXT("Bip01-Pelvis")); bPruebaMira = true;
					const float D = FVector::Dist(CamaraOjos->GetActorLocation(), PruebaMira);
					CamaraOjos->GetCameraComponent()->SetFieldOfView(FMath::Clamp(2.f * FMath::RadiansToDegrees(FMath::Atan(55.f / FMath::Max(D, 50.f))), 8.f, FovOjos));
					if (Ts >= TAudFoto)
					{
						TAudFoto = Ts + 0.25f;
						const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_Auditoria") / TEXT("m14") / FString::Printf(TEXT("%05.2f.png"), Ts);
						FScreenshotRequest::RequestScreenshot(Ruta, false, false);
					}
				}
		return;
	}
	const bool bModo4 = CVarATMPrueba.GetValueOnGameThread() == 4;
	// modo 4: al arrancar, altura de la pelvis de cada personaje (visible y fuente) para ver si alguien queda en la pose de referencia
	if (bModo4 && Ts < 14.f && Ts >= TAudFoto4)
	{
		TAudFoto4 = Ts + 0.5f;
		FString L;
		for (FATMVidaPj& P : Vida)
		{
			USkeletalMeshComponent* V = P.Visible.Get(); USkeletalMeshComponent* F = P.Fuente.Get();
			L += FString::Printf(TEXT(" %s=%.0f/%.0f%s"), P.Actor.IsValid() ? *P.Actor->GetActorNameOrLabel() : TEXT("?"),
				V ? V->GetSocketLocation(TEXT("Bip01-Pelvis")).Z : -1.f, F ? F->GetSocketLocation(TEXT("Bip01-Pelvis")).Z : -1.f, (V && V->IsVisible()) ? TEXT("") : TEXT("(oculto)"));
		}
		UE_LOG(LogATM, Display, TEXT("ATM_AUD pelvis t=%.2f%s"), Ts, *L);
	}
	if (!CamaraOjos || Ts < (bModo4 ? 0.3f : 9.5f) || Ts > Duracion + 1.f) return;
	const bool bCerca = bModo4 || CVarATMPrueba.GetValueOnGameThread() == 6;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return;
	if (Ts >= TAudFoto)
	{
		// proximo personaje que se ve desde la silla (dentro del giro posible de la cabeza)
		const FVector O = CamaraOjos->GetActorLocation();
		bool bHay = false;
		for (int32 n = 0; n < Vida.Num(); ++n)
		{
			AudPj = (AudPj + 1) % Vida.Num();
			USkeletalMeshComponent* V = Vida[AudPj].Visible.IsValid() ? Vida[AudPj].Visible.Get() : Vida[AudPj].Fuente.Get();
			if (!V) continue;
			const FVector P = V->GetSocketLocation(TEXT("Bip01-Spine2"));
			const float Yaw = (P - O).Rotation().Yaw;
			// modo 4: solo quien esta de pie o en movimiento (levantarse, caminar, esperar parado), visible
			if (CVarATMPrueba.GetValueOnGameThread() == 4 && (AudPj == IEntrevistador || (Vida[AudPj].Estado == 0 && Ts > 9.5f) || !V->ShouldRender() || FVector::Dist(O, P) > 900.f)) continue;
			// modo 6: todos los que se ven (sentados incluidos) de cerca, hasta los 45 s
			if (CVarATMPrueba.GetValueOnGameThread() == 6 && (AudPj == IEntrevistador || !V->ShouldRender() || FVector::Dist(O, P) > 900.f || Ts > 45.f)) continue;
			if (FMath::Abs(FMath::FindDeltaAngleDegrees(-90.f, Yaw)) < 105.f) { bHay = true; break; }
		}
		if (!bHay && bCerca) { TAudFoto = Ts + 0.25f; AudPaso = 99; return; }
		TAudFoto = Ts + (bCerca ? 0.7f : AudPj == IEntrevistador ? 3.f : 2.f); AudPaso = 0;
		// solo en la prueba: encuadre de cuerpo entero (zoom de camara segun la distancia)
		{
			float Fov = FovOjos;
			if (Vida.IsValidIndex(AudPj) && AudPj != IEntrevistador)
				if (USkeletalMeshComponent* V = Vida[AudPj].Visible.IsValid() ? Vida[AudPj].Visible.Get() : Vida[AudPj].Fuente.Get())
					Fov = FMath::Clamp(2.f * FMath::RadiansToDegrees(FMath::Atan(115.f / FMath::Max(FVector::Dist(O, V->GetSocketLocation(TEXT("Bip01-Spine2"))), 50.f))), 14.f, FovOjos);
			CamaraOjos->GetCameraComponent()->SetFieldOfView(Fov);
		}
	}
	// con el entrevistador: tambien de cerca (la interaccion "mirar mas de cerca" de siempre)
	const bool bJefe = AudPj == IEntrevistador && Interaccion && Interactivos.IsValidIndex(1) && Interactivos[1].Actor && Ts > TSentado + InteraccionesDesde + 0.5f && Ts < TFinInteracciones - 3.f;
	if (bJefe)
	{
		UATMInteractivo* IC = Interactivos[1].Actor->FindComponentByClass<UATMInteractivo>();
		PruebaMira = IC ? IC->PuntoObjetivo() : Interactivos[1].Actor->GetActorLocation(); bPruebaMira = true;
		if (AudPaso == 0 && Ts >= TAudFoto - 2.6f) { AudPaso = 10; Interaccion->Simular(EKeys::E); }
		if (AudPaso == 10 && Ts >= TAudFoto - 1.3f)
		{
			AudPaso = 11;
			const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_Auditoria") / TEXT("trabajo") / FString::Printf(TEXT("%03d_%05.1f_JEFE_CERCA.png"), PruebaFoto++, Ts);
			FScreenshotRequest::RequestScreenshot(Ruta, false, false);
			UE_LOG(LogATM, Display, TEXT("ATM_AUD foto %s t=%.2f (de cerca)"), *FPaths::GetCleanFilename(Ruta), Ts);
		}
		if (AudPaso == 11 && Ts >= TAudFoto - 0.8f) { AudPaso = 12; if (Interaccion->Ocupado()) Interaccion->Simular(EKeys::E); }
		return;
	}
	if (Vida.IsValidIndex(AudPj))
		if (USkeletalMeshComponent* V = Vida[AudPj].Visible.IsValid() ? Vida[AudPj].Visible.Get() : Vida[AudPj].Fuente.Get())
		{ PruebaMira = V->GetSocketLocation(TEXT("Bip01-Spine2")); bPruebaMira = true; }
	if (AudPaso == 0 && Ts >= TAudFoto - (bCerca ? 0.35f : 0.7f))
	{
		AudPaso = 1;
		const FString Nom = Vida.IsValidIndex(AudPj) && Vida[AudPj].Actor.IsValid() ? Vida[AudPj].Actor->GetActorNameOrLabel() : TEXT("?");
		const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_Auditoria") / TEXT("trabajo") / FString::Printf(TEXT("%03d_%05.1f_%s.png"), PruebaFoto++, Ts, *Nom);
		FScreenshotRequest::RequestScreenshot(Ruta, false, false);
		FString Pos;
		for (FATMVidaPj& P : Vida)
			if (USkeletalMeshComponent* V = P.Visible.IsValid() ? P.Visible.Get() : P.Fuente.Get())
			{
				FVector2D A, B;
				if (PC->ProjectWorldLocationToScreen(V->GetSocketLocation(TEXT("Bip01-Head")), A) && PC->ProjectWorldLocationToScreen(V->GetSocketLocation(TEXT("Bip01-Pelvis")), B))
					Pos += FString::Printf(TEXT(" %s=%.0f,%.0f,%.0f,%.0f"), P.Actor.IsValid() ? *P.Actor->GetActorNameOrLabel() : TEXT("?"), A.X, A.Y, B.X, B.Y);
			}
		UE_LOG(LogATM, Display, TEXT("ATM_AUD foto %s t=%.2f estado=%d%s"), *FPaths::GetCleanFilename(Ruta), Ts, Vida.IsValidIndex(AudPj) ? Vida[AudPj].Estado : -1, *Pos);
	}
}

// prueba del reloj (atm.Prueba 2): aviso, zoom, sigue andando 30 s, sale con E, sale con Esc, el vaso sigue funcionando
void AATMDirector::PruebaReloj(float Ts)
{
	if (!Interaccion || !CamaraOjos) return;
	AATMReloj* Reloj = nullptr;
	for (TActorIterator<AATMReloj> It(GetWorld()); It; ++It) { Reloj = *It; break; }
	if (!Reloj) { UE_LOG(LogATM, Warning, TEXT("ATM_PRUEBA reloj: no hay reloj en el nivel")); return; }
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	auto Foto = [&](const TCHAR* Nombre)
	{
		const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_PruebaReloj") / FString::Printf(TEXT("%02d_%s.png"), PruebaFoto++, Nombre);
		FScreenshotRequest::RequestScreenshot(Ruta, true, false);
		USceneComponent* Seg = nullptr; TArray<USceneComponent*> Cs; Reloj->GetComponents(Cs);
		for (USceneComponent* C : Cs) if (C && C->GetName() == TEXT("Pivote_Segundo")) Seg = C;
		UE_LOG(LogATM, Display, TEXT("ATM_PRUEBA foto %s t=%.2f fov=%.1f ocupado=%d observando=%d segundero=%.1f hora=%s"), Nombre, Ts, CamaraOjos->GetCameraComponent()->FieldOfView,
			Interaccion->Ocupado() ? 1 : 0, Interaccion->Observando() ? 1 : 0, Seg ? Seg->GetRelativeRotation().Roll : -999.f, *FDateTime::Now().ToString(TEXT("%H:%M:%S")));
	};
	auto Mirar = [&](const FVector& P) { PruebaMira = P; bPruebaMira = true; };
	FVector Vaso = Interactivos.IsValidIndex(0) && Interactivos[0].Actor ? Interactivos[0].Actor->GetActorLocation() : FVector::ZeroVector;
	if (Interactivos.IsValidIndex(0) && Interactivos[0].Actor) if (UATMInteractivo* C = Interactivos[0].Actor->FindComponentByClass<UATMInteractivo>()) Vaso = C->PuntoObjetivo();
	struct FPaso { float T; int32 Que; const TCHAR* Nombre; };   // 0 mirar reloj, 1 mirar vaso, 2 E, 5 foto, 6 Esc, 7 mirar al frente, 9 salir
	static const FPaso Guion[] = {
		{ 10.0f, 7, TEXT("") }, { 10.6f, 5, TEXT("vista_normal") },
		{ 11.2f, 0, TEXT("") }, { 12.0f, 5, TEXT("reloj_aviso") }, { 12.4f, 2, TEXT("") }, { 12.6f, 5, TEXT("reloj_transicion") }, { 13.4f, 5, TEXT("reloj_zoom") },
		{ 15.4f, 5, TEXT("reloj_zoom_2s") }, { 43.4f, 5, TEXT("reloj_zoom_30s") }, { 44.0f, 2, TEXT("") }, { 44.8f, 5, TEXT("reloj_salio_E") },
		{ 46.0f, 2, TEXT("") }, { 47.0f, 5, TEXT("reloj_zoom_otra_vez") }, { 47.4f, 6, TEXT("") }, { 48.2f, 5, TEXT("reloj_salio_Esc") },
		{ 49.0f, 7, TEXT("") }, { 50.0f, 1, TEXT("") }, { 50.8f, 5, TEXT("vaso_aviso") }, { 51.2f, 2, TEXT("") }, { 52.4f, 5, TEXT("vaso_levantado") },
		{ 56.0f, 5, TEXT("vaso_devuelto") }, { 57.0f, 0, TEXT("") }, { 58.0f, 5, TEXT("reloj_sigue_andando") }, { 59.0f, 9, TEXT("") },
	};
	while (PruebaPaso < (int32)UE_ARRAY_COUNT(Guion) && Ts >= Guion[PruebaPaso].T)
	{
		const FPaso& P = Guion[PruebaPaso++];
		switch (P.Que)
		{
		case 0: Mirar(Reloj->CentroEsfera()); break;
		case 1: Mirar(Vaso); break;
		case 2: Interaccion->Simular(EKeys::E); break;
		case 5: Foto(P.Nombre); break;
		case 6: Interaccion->Cerrar(false); UE_LOG(LogATM, Display, TEXT("ATM_PRUEBA Esc")); break;
		case 7: Mirar(CamaraOjos->GetActorLocation() + FRotator(-6.f, -90.f, 0.f).Vector() * 300.f); break;
		case 9: if (GLog) GLog->Flush(); UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false); return;
		}
	}
}

// recorrido automatico para probar (atm.Prueba 1): mira cada objeto, aprieta E, pasa paginas y saca capturas
void AATMDirector::Prueba(float Ts, float Dt)
{
	if (!Interaccion || !CamaraOjos) return;
	auto Punto = [&](int32 i) -> FVector
	{
		if (!Interactivos.IsValidIndex(i) || !Interactivos[i].Actor) return FVector::ZeroVector;
		UATMInteractivo* C = Interactivos[i].Actor->FindComponentByClass<UATMInteractivo>();
		return C ? C->PuntoObjetivo() : Interactivos[i].Actor->GetActorLocation();
	};
	auto Foto = [&](const TCHAR* Nombre)
	{
		const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_Prueba") / FString::Printf(TEXT("%02d_%s.png"), PruebaFoto++, Nombre);
		FScreenshotRequest::RequestScreenshot(Ruta, true, false);
		const float Fov = CamaraOjos->GetCameraComponent()->FieldOfView;
		FString Pos;
		for (const FATMInteractivoCfg& K : Interactivos) if (K.Actor) Pos += FString::Printf(TEXT(" %s=(%.1f,%.1f,%.1f)"), *K.Actor->GetActorNameOrLabel(), K.Actor->GetActorLocation().X, K.Actor->GetActorLocation().Y, K.Actor->GetActorLocation().Z);
		UE_LOG(LogATM, Display, TEXT("ATM_PRUEBA foto %s t=%.2f fov=%.1f ocupado=%d%s"), Nombre, Ts, Fov, Interaccion->Ocupado() ? 1 : 0, *Pos);
	};
	if (bPruebaMira)
	{
		const FVector O = CamaraOjos->GetActorLocation();
		PruebaMira = O + FRotator(0.f, PruebaGiro, 0.f).RotateVector(Punto(PruebaObj) - O);
	}
	struct FPaso { float T; int32 Que; int32 Objeto; const TCHAR* Nombre; };
	// Que: 0 mirar objeto, 1 mirar a un costado del objeto, 2 tecla E, 3 tecla D, 4 tecla A, 5 foto, 6 tecla Esc
	static const FPaso Guion[] = {
		{ 11.0f, 0, 0, TEXT("") }, { 11.6f, 5, 0, TEXT("vaso_aviso") }, { 12.2f, 1, 0, TEXT("") }, { 12.8f, 5, 0, TEXT("vaso_mira_afuera") },
		{ 13.4f, 0, 0, TEXT("") }, { 14.0f, 2, 0, TEXT("") }, { 14.6f, 5, 0, TEXT("vaso_levantado") }, { 15.0f, 2, 0, TEXT("") }, { 15.3f, 5, 0, TEXT("vaso_tomando") }, { 15.8f, 5, 0, TEXT("vaso_tomando_b") }, { 16.3f, 5, 0, TEXT("vaso_tomando_c") },
		{ 17.4f, 2, 0, TEXT("") }, { 18.5f, 5, 0, TEXT("vaso_devuelto") },
		{ 20.0f, 0, 1, TEXT("") }, { 20.6f, 5, 0, TEXT("jefe_aviso") }, { 21.0f, 2, 0, TEXT("") }, { 21.8f, 5, 0, TEXT("jefe_zoom") },
		{ 23.0f, 1, 1, TEXT("") }, { 24.0f, 5, 0, TEXT("jefe_mira_afuera") },
		{ 26.0f, 0, 2, TEXT("") }, { 26.6f, 5, 0, TEXT("papel_rodillas_aviso") }, { 27.0f, 2, 0, TEXT("") }, { 28.2f, 5, 0, TEXT("papel_leyendo") },
		{ 33.0f, 5, 0, TEXT("papel_sigue") }, { 33.4f, 2, 0, TEXT("") }, { 34.6f, 5, 0, TEXT("papel_devuelto") },
		{ 36.0f, 0, 2, TEXT("") }, { 36.4f, 2, 0, TEXT("") }, { 37.0f, 6, 0, TEXT("") }, { 38.0f, 5, 0, TEXT("papel_esc") },
		{ 40.0f, 0, 3, TEXT("") }, { 40.6f, 5, 0, TEXT("cafe_aviso") }, { 41.0f, 2, 0, TEXT("") }, { 41.8f, 5, 0, TEXT("cafe_levanta") },
		{ 43.0f, 5, 0, TEXT("cafe_camina") }, { 44.8f, 5, 0, TEXT("cafe_maquina") }, { 46.6f, 5, 0, TEXT("cafe_prepara") }, { 48.6f, 5, 0, TEXT("cafe_agarra") },
		{ 50.0f, 5, 0, TEXT("cafe_vuelve") }, { 51.5f, 5, 0, TEXT("cafe_sienta") }, { 56.0f, 5, 0, TEXT("cafe_sentado") },
		{ 57.0f, 0, 4, TEXT("") }, { 57.6f, 5, 0, TEXT("cafe_aviso_tomar") }, { 58.0f, 2, 0, TEXT("") }, { 59.6f, 5, 0, TEXT("cafe_tomando") }, { 63.0f, 5, 0, TEXT("cafe_desaparecio") },
		{ 135.0f, 0, 2, TEXT("") }, { 135.5f, 2, 0, TEXT("") }, { 138.2f, 5, 0, TEXT("papel_antes_final") }, { 139.6f, 5, 0, TEXT("papel_cierre_auto") },
		{ 141.0f, 0, 0, TEXT("") }, { 141.4f, 2, 0, TEXT("") }, { 142.0f, 5, 0, TEXT("final_sin_aviso") }, { 145.f, 5, 0, TEXT("final_mensaje") },
	};
	while (PruebaPaso < (int32)UE_ARRAY_COUNT(Guion) && Ts >= Guion[PruebaPaso].T)
	{
		const FPaso& P = Guion[PruebaPaso++];
		switch (P.Que)
		{
		case 0: PruebaObj = P.Objeto; PruebaGiro = 0.f; bPruebaMira = true; break;
		case 1: PruebaObj = P.Objeto; PruebaGiro = 35.f; bPruebaMira = true; break;
		case 2: Interaccion->Simular(EKeys::E); break;
		case 3: Interaccion->Simular(EKeys::D); break;
		case 4: Interaccion->Simular(EKeys::A); break;
		case 5: Foto(P.Nombre); break;
		case 6: Interaccion->Cerrar(false); UE_LOG(LogATM, Display, TEXT("ATM_PRUEBA Esc")); break;
		}
	}
}
