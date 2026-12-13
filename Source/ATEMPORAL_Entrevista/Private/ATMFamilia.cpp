#include "ATMFamilia.h"
#include "ATMFamAnim.h"
#include "ATMFamHUD.h"
#include "ATMInteraccion.h"
#include "ATMReloj.h"
#include "ATMAuditoria.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "HAL/IConsoleManager.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieSceneSequencePlayer.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Animation/SkeletalMeshActor.h"
#include "Animation/AnimSequenceBase.h"
#include "AnimationRuntime.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/FontFace.h"
#include "Fonts/CompositeFont.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/GameplayStatics.h"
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
#include "Styling/SlateTypes.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/DateTime.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "InputCoreTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogATMFam, Log, All);

static FSlateColorBrush GFamBlanco(FLinearColor::White);
static float FSuave(float t) { t = FMath::Clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
static float FNAng(float a) { return FRotator::NormalizeAxis(a); }

// huesos que mueve la vida procedural (orden padre -> hijo)
static const TCHAR* GHuesosVida[] = {
	TEXT("Bip01-Spine1"), TEXT("Bip01-Spine2"), TEXT("Bip01-Neck"), TEXT("Bip01-Head"), TEXT("Bip01-LEye"), TEXT("Bip01-REye"), TEXT("Bip01-MJaw"),
	TEXT("Bip01-L-Clavicle"), TEXT("Bip01-L-UpperArm"), TEXT("Bip01-L-Forearm"), TEXT("Bip01-L-Hand"),
	TEXT("Bip01-R-Clavicle"), TEXT("Bip01-R-UpperArm"), TEXT("Bip01-R-Forearm"), TEXT("Bip01-R-Hand") };
enum { HSpine1, HSpine2, HNeck, HHead, HEyeL, HEyeR, HJaw, HClavL, HUpperL, HForeL, HHandL, HClavR, HUpperR, HForeR, HHandR, HNum };

// espacio de componente de los familiares: miran a +Y, Z arriba
static const FVector GF(0.f, 1.f, 0.f), GUp(0.f, 0.f, 1.f), GLat(1.f, 0.f, 0.f);
static FQuat QEntre(const FVector& A, const FVector& B) { return FQuat::FindBetweenNormals(A.GetSafeNormal(), B.GetSafeNormal()); }
static FQuat QInclina(float Grados) { const float a = FMath::DegreesToRadians(Grados); return QEntre(GUp, GUp * FMath::Cos(a) + GF * FMath::Sin(a)); }
static FQuat QLado(float Grados) { const float a = FMath::DegreesToRadians(Grados); return QEntre(GUp, GUp * FMath::Cos(a) + GLat * FMath::Sin(a)); }
static FQuat QGira(float Grados) { const float a = FMath::DegreesToRadians(Grados); return QEntre(GF, GF * FMath::Cos(a) + GLat * FMath::Sin(a)); }
static FVector DirYP(float YawG, float PitchG)
{
	const float y = FMath::DegreesToRadians(YawG), p = FMath::DegreesToRadians(PitchG);
	return GF * FMath::Cos(p) * FMath::Cos(y) + GLat * FMath::Cos(p) * FMath::Sin(y) + GUp * FMath::Sin(p);
}
// rota el vector V hacia Hacia (componente perpendicular) un angulo dado
static FQuat QHacia(const FVector& V, const FVector& Hacia, float Grados)
{
	const FVector v = V.GetSafeNormal();
	FVector p = Hacia - v * FVector::DotProduct(v, Hacia);
	if (p.SizeSquared() < 1.e-6f) return FQuat::Identity;
	p.Normalize();
	const float a = FMath::DegreesToRadians(Grados);
	return QEntre(v, v * FMath::Cos(a) + p * FMath::Sin(a));
}
static TArray<FString> Partir(const FString& S, const TCHAR* Sep)
{
	TArray<FString> R; S.ParseIntoArray(R, Sep, true);
	for (FString& x : R) x.TrimStartAndEndInline();
	return R;
}
static FString ValorDe(const FString& Lista, const FString& Clave)
{
	for (const FString& Par : Partir(Lista, TEXT(",")))
	{
		FString K, V;
		if (Par.Split(TEXT(":"), &K, &V) && K.TrimStartAndEnd() == Clave) return V.TrimStartAndEnd();
	}
	return FString();
}

AATMFamilia::AATMFamilia()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;      // despues de animar: la camara sigue la cabeza del mismo cuadro
	TextoIntro = FText::FromString(TEXT("¡Tu abuela te invita a un almuerzo familiar después de mucho tiempo sin verlos!"));
	TextoComenzar = FText::FromString(TEXT("Comenzar"));
	TextoBotonFinal = FText::FromString(TEXT("Almorcé con mi familia"));
	TextoFin = FText::FromString(TEXT("Fin de la etapa Familia"));
}

float AATMFamilia::TiempoSecuencia() const
{
	if (!Secuencia || !Secuencia->GetSequencePlayer()) return 0.f;
	return float(Secuencia->GetSequencePlayer()->GetCurrentTime().AsSeconds());
}

void AATMFamilia::IrA(float T)
{
	if (!Secuencia || !Secuencia->GetSequencePlayer()) return;
	FMovieSceneSequencePlaybackParams P;
	P.Time = T; P.PositionType = EMovieScenePositionType::Time; P.UpdateMethod = EUpdatePositionMethod::Jump;
	Secuencia->GetSequencePlayer()->SetPlaybackPosition(P);
}

// ======================================================================== HUD
FSlateFontInfo AATMFamilia::Fuente(UObject* Cara, float Tam, const ANSICHAR* Estilo) const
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

TSharedRef<SWidget> AATMFamilia::BotonAtemporal(const FText& Texto, FOnClicked Click, float Tam)
{
	static FSlateRoundedBoxBrush Pill(ATMFam::Rosa(), 32.f);
	static FSlateRoundedBoxBrush PillH(FLinearColor::FromSRGBColor(FColor(206, 16, 120)), 32.f);
	static FButtonStyle Estilo = FButtonStyle().SetNormal(Pill).SetHovered(PillH).SetPressed(PillH)
		.SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	return SNew(SButton).ButtonStyle(&Estilo).ContentPadding(FMargin(46.f, 13.f)).Cursor(EMouseCursor::Hand).OnClicked(Click)
		[ SNew(STextBlock).Text(Texto).Font(Fuente(FuenteBold, Tam, "Bold")).ColorAndOpacity(FLinearColor::White) ];
}

int32 AATMFamilia::PreguntaDeEspera(int32 Espera) const
{
	// la pregunta que se responde es la ultima linea con signo de pregunta antes de la espera
	if (!EsperaT0.IsValidIndex(Espera)) return -1;
	int32 Ultima = -1, Preg = -1;
	for (int32 i = 0; i < LineaT0.Num(); ++i)
	{
		if (LineaT1[i] > EsperaT0[Espera] + 0.01f) continue;
		if (Espera > 0 && LineaT0[i] < EsperaRespT1[Espera - 1]) continue;
		Ultima = i;
		if (LineaTexto.IsValidIndex(i) && LineaTexto[i].TrimEnd().EndsWith(TEXT("?"))) Preg = i;
	}
	return Preg >= 0 ? Preg : Ultima;
}

void AATMFamilia::BeginPlay()
{
	Super::BeginPlay();
	Elegida.Init(-1, EsperaT0.Num()); TElegida.Init(-1.f, EsperaT0.Num()); TElegidaReal.Init(0.0, EsperaT0.Num());
	RegistroJson = MakeShared<FJsonObject>();
	RegistroJson->SetStringField(TEXT("etapa"), TEXT("Familia"));
	RegistroJson->SetStringField(TEXT("inicio"), FDateTime::Now().ToIso8601());
	if (Secuencia && Secuencia->GetSequencePlayer() && Secuencia->GetSequencePlayer()->IsPlaying())
		Secuencia->GetSequencePlayer()->Stop();                 // la conversacion espera al clic en "Comenzar"
	if (Secuencia && Secuencia->GetSequencePlayer()) IrA(0.f);

	// ---- v04: sin introduccion. Solo negro, que funde al almuerzo apenas el jugador esta listo.
	TSharedPtr<SBorder> Fondo;
	Intro = SNew(SOverlay)
		+ SOverlay::Slot()
		[ SAssignNew(Fondo, SBorder).BorderImage(&GFamBlanco).BorderBackgroundColor(FLinearColor::Black).Padding(0) ];
	Intro->SetVisibility(EVisibility::HitTestInvisible);
	IntroFondo = Fondo; IntroContenido.Reset();
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(Intro.ToSharedRef(), 100);

	// ---- HUD de dialogo: etiqueta rosa con el nombre, globo crema con borde rosa y, debajo, las opciones (horizontal, zona inferior)
	static FSlateRoundedBoxBrush Etiqueta(ATMFam::Rosa(), 30.f);
	Globo = SNew(SOverlay)
		+ SOverlay::Slot().Padding(FMargin(0.f, 27.f, 0.f, 0.f))
		[
			SNew(SOverlay)
			+ SOverlay::Slot() [ SNew(SATMFamDeco).Tipo(EATMFamDeco::Globo) ]
			+ SOverlay::Slot().VAlign(VAlign_Center).Padding(FMargin(58.f, 40.f, 270.f, 30.f))
			[
				SAssignNew(SubTexto, STextBlock).Font(Fuente(FuenteSemi, 26.f, "Bold")).ColorAndOpacity(ATMFam::Tinta())
				.AutoWrapText(true).LineHeightPercentage(1.08f)
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(46.f, 0.f, 0.f, 0.f))
		[
			SNew(SBorder).BorderImage(&Etiqueta).Padding(FMargin(30.f, 7.f, 30.f, 6.f))
			[ SAssignNew(SubNombre, STextBlock).Font(Fuente(FuenteBold, 19.f, "Bold")).ColorAndOpacity(FLinearColor::White) ]
		];
	Subtitulo = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 0.f, 38.f))
		[
			SNew(SBox).WidthOverride(AnchoHUD)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight() [ Globo.ToSharedRef() ]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(28.f, 14.f, 28.f, 0.f)) [ SAssignNew(CajaOpciones, SVerticalBox) ]
			]
		];
	Subtitulo->SetVisibility(EVisibility::Collapsed);
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(Subtitulo.ToSharedRef(), 80);

	PrepararVida();
	PrepararSonido();
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia inicio: negro, la conversacion arranca sola (familiares con vida: %d, voces: %d)"), Vida.Num(), VozSonido.Num());
}

void AATMFamilia::EndPlay(const EEndPlayReason::Type Reason)
{
	QuitarWidget(Intro); QuitarWidget(Subtitulo); QuitarWidget(BotonFinal); QuitarWidget(Fin);
	if (Interaccion) Interaccion->Finalizar();
	Opciones.Reset(); CajaOpciones.Reset(); Globo.Reset();
	for (UAudioComponent* A : Audios) if (A) A->Stop();
	if (AudioMusica) AudioMusica->Stop();
	if (AudioAmbiente) AudioAmbiente->Stop();
	if (AudioJugador) AudioJugador->Stop();
	if (Aud.IsValid()) Aud->Guardar(TEXT("familia"));
	Super::EndPlay(Reason);
}

void AATMFamilia::QuitarWidget(TSharedPtr<SWidget>& W)
{
	if (W.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(W.ToSharedRef());
	W.Reset();
}

bool AATMFamilia::PrepararJugador()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->GetPawn()) return false;
	APawn* P = PC->GetPawn();
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);
	if (ACharacter* C = Cast<ACharacter>(P)) { C->GetCharacterMovement()->SetMovementMode(MOVE_None); C->JumpMaxCount = 0; }
	P->SetActorEnableCollision(false); P->SetActorHiddenInGame(true);
	PC->SetControlRotation(FRotator(PitchInicial, YawBase, 0.f));
	if (CamaraOjos)
	{
		CamaraOjos->GetCameraComponent()->SetFieldOfView(FovOjos);
		CamaraOjos->GetRootComponent()->SetUsingAbsoluteRotation(true);
		PC->SetViewTargetWithBlend(CamaraOjos, 0.f);
	}
	PC->bShowMouseCursor = false;                       // sin introduccion: la escena arranca sola
	PC->SetInputMode(FInputModeGameOnly());
	return true;
}

void AATMFamilia::ModoCursor(bool bCursor)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return;
	if (bCursor)
	{
		PC->SetIgnoreLookInput(true);                       // la orientacion actual se conserva
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI M; M.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); M.SetHideCursorDuringCapture(false);
		PC->SetInputMode(M);
	}
	else
	{
		RotGuardada = PC->GetControlRotation();
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
		FramesBloqueoMirada = 6;                            // la mirada se libera en Tick, sin el salto del cursor
	}
}

FReply AATMFamilia::OnComenzar()
{
	if (bComenzado) return FReply::Handled();
	bComenzado = true;
	TRealInicio = FPlatformTime::Seconds() + 0.3;                // unos cuadros en negro antes del fundido
	if (IntroContenido.IsValid()) IntroContenido->SetVisibility(EVisibility::Collapsed);
	if (Intro.IsValid()) Intro->SetVisibility(EVisibility::HitTestInvisible);
	if (Secuencia && Secuencia->GetSequencePlayer()) { IrA(0.f); Secuencia->GetSequencePlayer()->Play(); }
	ModoCursor(false);
	// musica y ambiente del almuerzo entran muy suaves con la escena
	if (AudioMusica && !AudioMusica->IsPlaying()) { AudioMusica->SetVolumeMultiplier(VolMusica); AudioMusica->FadeIn(3.5f, 1.f); }
	if (AudioAmbiente && !AudioAmbiente->IsPlaying()) { AudioAmbiente->SetVolumeMultiplier(VolAmbiente); AudioAmbiente->FadeIn(2.5f, 1.f); }
	MusicaActual = 1.f; bSonidoIniciado = true;
	Registrar(TEXT("comenzar"), nullptr);
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia Comenzar: conversacion iniciada"));
	return FReply::Handled();
}

void AATMFamilia::MostrarSubtitulo(const FString& Nombre, const FString& Texto)
{
	if (!Subtitulo.IsValid()) return;
	SubNombre->SetText(FText::FromString(Nombre.ToUpper()));
	SubTexto->SetText(FText::FromString(Texto));
	if (Subtitulo->GetVisibility() == EVisibility::Collapsed) HudAparece = 0.f;
	Subtitulo->SetVisibility(EVisibility::SelfHitTestInvisible);
}

void AATMFamilia::OcultarSubtitulo()
{
	if (Subtitulo.IsValid()) Subtitulo->SetVisibility(EVisibility::Collapsed);
}

void AATMFamilia::MostrarOpciones(int32 Espera)
{
	EsperaActiva = Espera;
	// la pregunta queda en el globo y las opciones aparecen debajo (misma estructura que la referencia)
	const int32 Q = PreguntaDeEspera(Espera);
	if (LineaNombre.IsValidIndex(Q) && LineaTexto.IsValidIndex(Q)) MostrarSubtitulo(LineaNombre[Q], LineaTexto[Q]);
	LineaVisible = -50 - Espera;
	static FButtonStyle Vacio = FButtonStyle().SetNormal(FSlateNoResource()).SetHovered(FSlateNoResource()).SetPressed(FSlateNoResource())
		.SetDisabled(FSlateNoResource()).SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f));
	CajaOpciones->ClearChildren();
	HoverObj.Reset(); HoverVal.Reset(); PulsoVal.Reset(); OpcionVisibleIndice.Reset();
	OpcionPendiente = -1;
	int32 Local = 0;
	for (int32 i = 0; i < OpcionTexto.Num(); ++i)
	{
		if (!OpcionEspera.IsValidIndex(i) || OpcionEspera[i] != Espera) continue;
		const int32 k = Local++;
		HoverObj.Add(0.f); HoverVal.Add(0.f); PulsoVal.Add(0.f); OpcionVisibleIndice.Add(i);
		CajaOpciones->AddSlot().AutoHeight().Padding(0.f, 6.f)
		[
			SNew(SButton).ButtonStyle(&Vacio).ContentPadding(FMargin(0.f)).Cursor(EMouseCursor::Hand)
			.OnClicked(FOnClicked::CreateUObject(this, &AATMFamilia::OnOpcionClick, i))
			.OnHovered_Lambda([this, k]() { if (HoverObj.IsValidIndex(k)) HoverObj[k] = 1.f; })
			.OnUnhovered_Lambda([this, k]() { if (HoverObj.IsValidIndex(k)) HoverObj[k] = 0.f; })
			.RenderTransformPivot(FVector2D(0.5f, 0.5f))
			.RenderTransform_Lambda([this, k]() -> TOptional<FSlateRenderTransform>
			{
				const float h = HoverVal.IsValidIndex(k) ? HoverVal[k] : 0.f, p = PulsoVal.IsValidIndex(k) ? PulsoVal[k] : 0.f;
				return FSlateRenderTransform(FScale2f(1.f + 0.012f * h - 0.016f * p), FVector2f(0.f, -3.f * h + 1.5f * p));
			})
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SATMFamDeco).Tipo(EATMFamDeco::Opcion).Variante(k)
					.Hover_Lambda([this, k]() { return HoverVal.IsValidIndex(k) ? HoverVal[k] : 0.f; })
					.Pulso_Lambda([this, k]() { return PulsoVal.IsValidIndex(k) ? PulsoVal[k] : 0.f; })
					.Tiempo_Lambda([this]() { return THud; })
				]
				+ SOverlay::Slot().VAlign(VAlign_Center).Padding(FMargin(38.f, 15.f, 150.f, 15.f))
				[
					SNew(STextBlock).Text(FText::FromString(OpcionTexto[i])).Font(Fuente(FuenteSemi, 19.5f, "Bold"))
					.ColorAndOpacity(ATMFam::Tinta()).AutoWrapText(true).LineHeightPercentage(1.05f)
				]
			]
		];
	}
	Opciones = CajaOpciones;
	ModoCursor(true);
	TSharedPtr<FJsonObject> D = MakeShared<FJsonObject>(); D->SetStringField(TEXT("espera"), EsperaId.IsValidIndex(Espera) ? EsperaId[Espera] : TEXT("?"));
	Registrar(TEXT("opciones_visibles"), D);
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia opciones visibles: %s"), EsperaId.IsValidIndex(Espera) ? *EsperaId[Espera] : TEXT("?"));
}

FReply AATMFamilia::OnOpcionClick(int32 Indice)
{
	// respuesta visual corta (el boton se hunde y se tine) y enseguida se registra la eleccion
	const int32 E = OpcionEspera.IsValidIndex(Indice) ? OpcionEspera[Indice] : -1;
	if (OpcionPendiente >= 0 || E < 0 || E != EsperaActiva || Elegida[E] >= 0) return FReply::Handled();
	OpcionPendiente = Indice; TOpcionPendiente = FPlatformTime::Seconds() + 0.16;
	const int32 k = OpcionVisibleIndice.IndexOfByKey(Indice);
	if (PulsoVal.IsValidIndex(k)) PulsoVal[k] = 1.f;
	return FReply::Handled();
}

FReply AATMFamilia::OnOpcion(int32 Indice)
{
	const int32 E = OpcionEspera.IsValidIndex(Indice) ? OpcionEspera[Indice] : -1;
	if (E < 0 || E != EsperaActiva || Elegida[E] >= 0) return FReply::Handled();     // evita selecciones dobles
	int32 Local = 0;
	for (int32 i = 0; i < Indice; ++i) if (OpcionEspera[i] == E) ++Local;
	Elegida[E] = Local; TElegida[E] = TiempoSecuencia();
	if (TElegidaReal.IsValidIndex(E)) TElegidaReal[E] = FPlatformTime::Seconds();
	EsperaActiva = -1;
	if (CajaOpciones.IsValid()) CajaOpciones->ClearChildren();
	Opciones.Reset(); HoverObj.Reset(); HoverVal.Reset(); PulsoVal.Reset(); OpcionVisibleIndice.Reset(); OpcionPendiente = -1;
	ModoCursor(false);
	MostrarSubtitulo(NombreParticipante, OpcionTexto[Indice]);
	LineaVisible = -100 - E;
	TSharedPtr<FJsonObject> D = MakeShared<FJsonObject>();
	D->SetStringField(TEXT("espera"), EsperaId.IsValidIndex(E) ? EsperaId[E] : TEXT("?"));
	D->SetNumberField(TEXT("opcion"), Local);
	D->SetStringField(TEXT("letra"), FString::Chr(TCHAR('A' + Local)));
	D->SetStringField(TEXT("texto"), OpcionTexto[Indice]);
	Registrar(TEXT("respuesta"), D);
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia respuesta %s: %c (%s)"), EsperaId.IsValidIndex(E) ? *EsperaId[E] : TEXT("?"), TCHAR('A' + Local), *OpcionTexto[Indice]);
	return FReply::Handled();
}

void AATMFamilia::MostrarBotonFinal()
{
	bFinalMostrado = true;
	OcultarSubtitulo();
	BotonFinal = SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 70.f, 60.f))
		[ BotonAtemporal(TextoBotonFinal, FOnClicked::CreateUObject(this, &AATMFamilia::OnFinal), 21.f) ];
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(BotonFinal.ToSharedRef(), 90);
	ModoCursor(true);
	Registrar(TEXT("boton_final_visible"), nullptr);
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia fin de la conversacion: boton final visible"));
}

FReply AATMFamilia::OnFinal()
{
	if (bFinalPulsado) return FReply::Handled();               // bEnding: el final no se dispara dos veces
	bFinalPulsado = true; TRealFinal = FPlatformTime::Seconds();
	if (Interaccion) Interaccion->Finalizar();
	QuitarWidget(BotonFinal);
	Registrar(TEXT("fin_etapa_familia"), nullptr);
	RegistroJson->SetBoolField(TEXT("terminada"), true);
	GuardarRegistro();
	if (AudioMusica) AudioMusica->FadeOut(FundidoSalida, 0.f);
	if (AudioAmbiente) AudioAmbiente->FadeOut(FundidoSalida, 0.f);
	// v04: fundido a negro (sin texto) y despues se cierra la aplicacion
	TSharedPtr<SBorder> Fondo; TSharedPtr<SWidget> Contenido;
	Fin = SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SAssignNew(Fondo, SBorder).BorderImage(&GFamBlanco).BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.f)).Padding(0)
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SAssignNew(Contenido, STextBlock).Text(TextoFin).Font(Fuente(FuenteMedia, 28.f, "Regular")).ColorAndOpacity(FLinearColor(0.93f, 0.93f, 0.95f, 1.f))
			]
		];
	FinFondo = Fondo; FinContenido = Contenido; FinContenido->SetVisibility(EVisibility::Collapsed); Fin->SetVisibility(EVisibility::HitTestInvisible);
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(Fin.ToSharedRef(), 110);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) { PC->SetIgnoreLookInput(true); PC->bShowMouseCursor = false; }
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia fin de la conversacion: fundido a negro"));
	return FReply::Handled();
}

void AATMFamilia::Registrar(const FString& Evento, TSharedPtr<FJsonObject> Datos)
{
	TSharedPtr<FJsonObject> E = Datos.IsValid() ? Datos : MakeShared<FJsonObject>();
	E->SetStringField(TEXT("evento"), Evento);
	E->SetNumberField(TEXT("t_secuencia"), TiempoSecuencia());
	E->SetNumberField(TEXT("t_real"), bComenzado ? FPlatformTime::Seconds() - TRealInicio : 0.0);
	RegistroEventos.Add(MakeShared<FJsonValueObject>(E));
	GuardarRegistro();
}

void AATMFamilia::GuardarRegistro()
{
	if (!RegistroJson.IsValid()) return;
	RegistroJson->SetArrayField(TEXT("eventos"), RegistroEventos);
	TArray<TSharedPtr<FJsonValue>> R;
	for (int32 e = 0; e < Elegida.Num(); ++e)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("espera"), EsperaId.IsValidIndex(e) ? EsperaId[e] : TEXT("?"));
		O->SetNumberField(TEXT("opcion"), Elegida[e]);
		R.Add(MakeShared<FJsonValueObject>(O));
	}
	RegistroJson->SetArrayField(TEXT("respuestas"), R);
	FString S; TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&S);
	FJsonSerializer::Serialize(RegistroJson.ToSharedRef(), W);
	FFileHelper::SaveStringToFile(S, *(FPaths::ProjectSavedDir() / TEXT("ATEMPORAL") / TEXT("familia_registro.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void AATMFamilia::ActualizarCamara()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !CamaraOjos) return;
	const FRotator CR = PC->GetControlRotation();
	const float Rel = FMath::Clamp(FNAng(CR.Yaw - YawBase), YawMin, YawMax);
	const float Pitch = FMath::Clamp(FNAng(CR.Pitch), PitchMin, PitchMax);
	const float Yaw = YawBase + Rel;
	if (FMath::Abs(FNAng(CR.Yaw - Yaw)) > 0.01f || FMath::Abs(FNAng(CR.Pitch) - Pitch) > 0.01f || FMath::Abs(CR.Roll) > 0.01f)
		PC->SetControlRotation(FRotator(Pitch, Yaw, 0.f));
	CamaraOjos->GetRootComponent()->SetWorldRotation(FRotator(Pitch, Yaw, 0.f));
	if (CuerpoCabeza && CuerpoCabeza->GetSkeletalMeshComponent())
	{
		const FTransform T = CuerpoCabeza->GetSkeletalMeshComponent()->GetSocketTransform(HuesoCabeza, RTS_World);
		const FRotator Rn(Pitch * 0.35f, Yaw, 0.f);           // el cuello acompana parte de la inclinacion
		CamaraOjos->GetRootComponent()->SetWorldLocation(T.GetLocation() + Rn.RotateVector(OjosOffset));
	}
}

// ======================================================================== VIDA DE LOS FAMILIARES
void AATMFamilia::PrepararVida()
{
	Vida.Reset();
	if (!bVidaFamiliares) return;
	struct FCaracter { const TCHAR* Id; float Energia, Gesto, Cabeza, Ritmo, Boca, Asiente; };
	static const FCaracter Tabla[] = {
		{ TEXT("abuela"),      0.85f, 0.80f, 1.00f, 0.82f, 0.90f, 1.15f },
		{ TEXT("mama"),        1.00f, 0.95f, 0.95f, 1.00f, 1.00f, 1.05f },
		{ TEXT("tio"),         0.95f, 1.10f, 0.85f, 0.92f, 1.05f, 0.90f },
		{ TEXT("tia"),         1.10f, 1.15f, 1.10f, 1.10f, 1.00f, 1.00f },
		{ TEXT("primo_chico"), 0.85f, 0.70f, 0.90f, 1.05f, 0.90f, 0.80f },
		{ TEXT("primo"),       1.00f, 0.95f, 1.00f, 1.00f, 1.00f, 0.90f },
		{ TEXT("novia"),       1.05f, 0.85f, 1.10f, 1.10f, 0.95f, 1.10f } };
	FVector Suma = FVector::ZeroVector; int32 N = 0;
	for (int32 i = 0; i < Familiares.Num(); ++i)
	{
		ASkeletalMeshActor* A = Familiares[i];
		if (!A || !A->GetSkeletalMeshComponent() || !A->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()) continue;
		FATMFamVida V;
		V.Actor = A; V.Comp = A->GetSkeletalMeshComponent();
		V.Id = FamiliarId.IsValidIndex(i) ? FamiliarId[i] : A->GetName();
		V.R.Initialize(int32(GetTypeHash(V.Id) & 0x7fffffff));
		for (const FCaracter& C : Tabla) if (V.Id == C.Id) { V.Energia = C.Energia; V.Gesto = C.Gesto; V.Cabeza = C.Cabeza; V.Ritmo = C.Ritmo; V.Boca = C.Boca; V.Asiente = C.Asiente; }
		// la toma facial existente (parpadeos y expresiones) se conserva y se muestrea al tiempo del guion
		UAnimSequenceBase* Cara = Cast<UAnimSequenceBase>(V.Comp->AnimationData.AnimToPlay);
		CarasGuardadas.Add(Cara);
		V.Comp->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		V.Comp->SetAnimInstanceClass(UATMFamAnim::StaticClass());
		V.Anim = Cast<UATMFamAnim>(V.Comp->GetAnimInstance());
		if (V.Anim) { V.Anim->Cara = Cara; for (const TCHAR* H : GHuesosVida) V.Anim->Datos.Huesos.Add(FName(H)); V.Anim->Datos.Deltas.Init(FQuat::Identity, HNum); }
		V.Comp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		const FReferenceSkeleton& RS = V.Comp->GetSkeletalMeshAsset()->GetRefSkeleton();
		auto Pos = [&RS](const TCHAR* Nom, FVector& Out) -> bool
		{
			const int32 Ix = RS.FindBoneIndex(FName(Nom));
			if (Ix == INDEX_NONE) return false;
			Out = FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, Ix).GetLocation(); return true;
		};
		Pos(TEXT("Bip01-Head"), V.PCabeza);
		V.bOjos = Pos(TEXT("Bip01-LEye"), V.POjoL) && Pos(TEXT("Bip01-REye"), V.POjoR);
		V.bBoca = Pos(TEXT("Bip01-MJaw"), V.PMandibula) && Pos(TEXT("Bip01-MBottomLip"), V.PLabio);
		const TCHAR* Lados[2] = { TEXT("L"), TEXT("R") };
		V.bManos = true;
		for (int32 s = 0; s < 2; ++s)
		{
			V.bManos &= Pos(*FString::Printf(TEXT("Bip01-%s-Clavicle"), Lados[s]), V.PClav[s]);
			V.bManos &= Pos(*FString::Printf(TEXT("Bip01-%s-UpperArm"), Lados[s]), V.PHombro[s]);
			V.bManos &= Pos(*FString::Printf(TEXT("Bip01-%s-Forearm"), Lados[s]), V.PCodo[s]);
			V.bManos &= Pos(*FString::Printf(TEXT("Bip01-%s-Hand"), Lados[s]), V.PMuneca[s]);
			V.bManos &= Pos(*FString::Printf(TEXT("Bip01-%s-Finger2"), Lados[s]), V.PDedo[s]);
		}
		if (V.bOjos)
		{
			// la pose sentada ya trae la cabeza girada: se mide para no sumar el giro dos veces
			FVector F0 = (V.POjoL + V.POjoR) * 0.5f - V.PCabeza; F0.Z = 0.f;
			if (F0.Normalize()) V.Y0 = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(F0, GLat), FVector::DotProduct(F0, GF)));
		}
		V.Mano = (V.bManos && V.PMuneca[0].Z > V.PMuneca[1].Z + 2.f) ? 0 : 1;      // la mano que esta sobre la mesa
		V.Respira = V.R.FRandRange(3.6f, 4.7f); V.Fase = V.R.FRand();
		V.TPostura = FPlatformTime::Seconds() + V.R.FRandRange(4.f, 12.f);
		V.TVistazo = FPlatformTime::Seconds() + V.R.FRandRange(2.f, 7.f);
		V.TManoEsc = FPlatformTime::Seconds() + V.R.FRandRange(5.f, 14.f);
		V.TAsentir = 0.0;
		for (float& F : V.FasesGesto) F = V.R.FRandRange(0.f, 6.28f);
		V.OffYaw = V.R.FRandRange(-4.f, 4.f); V.OffPitch = V.R.FRandRange(-2.5f, 2.f);
		V.Frac = V.R.FRandRange(0.45f, 0.85f);                 // unos giran la cabeza, otros casi solo los ojos
		V.DemoraBase = V.R.FRandRange(0.1f, 0.35f); V.VelCabeza = V.R.FRandRange(0.8f, 1.15f);
		V.TPostura = FPlatformTime::Seconds() + V.R.FRandRange(8.f, 20.f);
		V.TVistazo = FPlatformTime::Seconds() + V.R.FRandRange(5.f, 12.f);
		V.TManoEsc = FPlatformTime::Seconds() + V.R.FRandRange(8.f, 20.f);
		V.TProxParp = FPlatformTime::Seconds() + V.R.FRandRange(0.4f, 4.5f);
		if (V.Anim) V.Anim->Datos.bParpadeoPropio = true;
		Suma += A->GetActorLocation(); ++N;
		Vida.Add(V);
	}
	CentroMesa = N ? Suma / float(N) : GetActorLocation();
	CentroMesa.Z = 78.f;
	// v19: la mano que gesticula es la que tiene lugar (no la que esta pegada al vecino); la otra apenas se mueve
	for (FATMFamVida& V : Vida)
	{
		if (!V.bManos || !V.Comp) continue;
		const FTransform CT = V.Comp->GetComponentTransform();
		float Libre[2];
		for (int32 s = 0; s < 2; ++s)
		{
			const FVector M = CT.TransformPosition(V.PMuneca[s]), Co = CT.TransformPosition(V.PCodo[s]);
			float Mejor = 1e6f;
			for (const FATMFamVida& O : Vida)
			{
				if (&O == &V || !O.Comp || !O.bManos) continue;
				const FTransform OT = O.Comp->GetComponentTransform();
				for (int32 k = 0; k < 2; ++k)
				{
					Mejor = FMath::Min(Mejor, FVector::Dist(M, OT.TransformPosition(O.PMuneca[k])));
					Mejor = FMath::Min(Mejor, FVector::Dist(M, OT.TransformPosition(O.PCodo[k])));
					Mejor = FMath::Min(Mejor, FVector::Dist(Co, OT.TransformPosition(O.PCodo[k])));
				}
				Mejor = FMath::Min(Mejor, FVector::Dist(M, OT.TransformPosition(O.PHombro[0] * 0.5f + O.PHombro[1] * 0.5f)));
			}
			Libre[s] = Mejor;
			V.EspacioMano[s] = FMath::Clamp((Mejor - 18.f) / 30.f, 0.15f, 1.f);
		}
		if (FMath::Abs(Libre[0] - Libre[1]) > 12.f) V.Mano = Libre[0] > Libre[1] ? 0 : 1;
		UE_LOG(LogATMFam, Display, TEXT("ATM Familia %s: mano que gesticula %s (lugar %.0f / %.0f cm)"), *V.Id, V.Mano == 0 ? TEXT("izq") : TEXT("der"), Libre[0], Libre[1]);
	}
	// v19: brazos en reposo: la mano que invade el lugar del vecino se recoge un poco y la que flota sobre la mesa se apoya
	{
		FCollisionQueryParams QP(TEXT("ATMApoyo"), true);
		for (FATMFamVida& O : Vida) if (O.Actor) QP.AddIgnoredActor(O.Actor);
		if (CuerpoCabeza) QP.AddIgnoredActor(CuerpoCabeza);
		for (FATMFamVida& V : Vida)
		{
			if (!V.bManos || !V.Comp) continue;
			const FTransform CT = V.Comp->GetComponentTransform();
			for (int32 s = 0; s < 2; ++s)
			{
				const FVector Sh = V.PHombro[s];
				auto Mano = [&](const FQuat& R, FVector& Mw, FVector& Dw)
				{
					Mw = CT.TransformPosition(Sh + R.RotateVector(V.PMuneca[s] - Sh));
					Dw = CT.TransformPosition(Sh + R.RotateVector(V.PDedo[s] - Sh));
				};
				auto Espacio = [&](const FVector& Mw, const FVector& Dw) -> float
				{
					float E = 1e6f;
					for (const FATMFamVida& O : Vida)
					{
						if (&O == &V || !O.Comp || !O.bManos) continue;
						const FTransform OT = O.Comp->GetComponentTransform();
						for (int32 k = 0; k < 2; ++k)
							for (const FVector& P : { OT.TransformPosition(O.PMuneca[k]), OT.TransformPosition(O.PCodo[k]), OT.TransformPosition(O.PDedo[k]) })
								E = FMath::Min(E, FMath::Min(FVector::Dist(Mw, P), FVector::Dist(Dw, P)));
					}
					return E;
				};
				FQuat Q = FQuat::Identity;
				FVector Mw, Dw; Mano(Q, Mw, Dw);
				const float E0 = Espacio(Mw, Dw);
				float Giro = 0.f;
				if (E0 < 30.f)
				{
					// el menor giro (en el hombro, horizontal) que le devuelve lugar al vecino
					float Mejor = E0;
					for (float A : { 4.f, -4.f, 8.f, -8.f, 12.f, -12.f })
					{
						const FQuat R(GUp, FMath::DegreesToRadians(A)); FVector M2, D2; Mano(R, M2, D2);
						const float E = Espacio(M2, D2);
						if (E > Mejor + 1.f) { Mejor = E; Q = R; Giro = A; if (E >= 30.f) break; }
					}
				}
				// apoyo: si la palma flota sobre la mesa (o se hunde), el brazo baja o sube lo justo
				Mano(Q, Mw, Dw);
				const FVector Palma = (Mw + Dw) * 0.5f;
				float Gap = 0.f; FString Sobre;
				FHitResult Hit;
				if (GetWorld()->LineTraceSingleByChannel(Hit, Palma + FVector(0.f, 0.f, 25.f), Palma - FVector(0.f, 0.f, 40.f), ECC_Visibility, QP) && Hit.GetActor())
				{
					Sobre = Hit.GetActor()->GetActorNameOrLabel();
					static const TCHAR* Mesa[] = { TEXT("Mesa"), TEXT("Plato"), TEXT("Servilleta"), TEXT("Camino"), TEXT("Comida"), TEXT("Vaso"), TEXT("Cubierto"), TEXT("Tenedor"), TEXT("Cuchillo"), TEXT("Fuente"), TEXT("Jarra") };
					bool bMesa = false; for (const TCHAR* M : Mesa) bMesa |= Sobre.Contains(M);
					Gap = (Palma.Z - 2.2f) - Hit.ImpactPoint.Z;
					// los dedos tambien: si la punta queda sobre el borde de un plato (o algo mas alto), manda lo mas alto
					const FVector Punta = Dw + (Dw - Mw).GetSafeNormal() * 5.f;
					for (const FVector& Pt : { Dw, Punta })
					{
						FHitResult H2;
						if (GetWorld()->LineTraceSingleByChannel(H2, Pt + FVector(0.f, 0.f, 25.f), Pt - FVector(0.f, 0.f, 40.f), ECC_Visibility, QP))
							Gap = FMath::Min(Gap, (Pt.Z - 1.2f) - H2.ImpactPoint.Z);
					}
					const FVector Brazo = Q.RotateVector(V.PMuneca[s] - Sh);
					const float Dh = FMath::Max(20.f, FVector(Brazo.X, Brazo.Y, 0.f).Size());
					if (bMesa && Gap > 0.8f && Gap < 18.f) Q = QHacia(Brazo, -GUp, FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((Gap - 0.3f) / Dh, 0.f, 0.45f)))) * Q;
					else if (bMesa && Gap < -0.5f && Gap > -10.f) Q = QHacia(Brazo, GUp, FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((-Gap + 0.3f) / Dh, 0.f, 0.3f)))) * Q;
					else Gap = 0.f;
				}
				// el antebrazo tampoco puede cortar el borde de un plato o la mesa: si lo hace, el brazo sube de a 1 grado
					int32 Sube = 0;
					{
						static const TCHAR* Cosas[] = { TEXT("Mesa"), TEXT("Plato"), TEXT("Servilleta"), TEXT("Camino"), TEXT("Comida"), TEXT("Vaso"), TEXT("Cubierto"), TEXT("Tenedor"), TEXT("Cuchillo"), TEXT("Fuente"), TEXT("Jarra") };
						auto Corta = [&](const FQuat& R) -> bool
						{
							const FVector Cw = CT.TransformPosition(Sh + R.RotateVector(V.PCodo[s] - Sh));
							FVector M2, D2; Mano(R, M2, D2);
							TArray<FHitResult> Hs;
							GetWorld()->SweepMultiByChannel(Hs, Cw, D2, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(2.0f), QP);
							for (const FHitResult& H : Hs)
							{
								if (!H.GetActor()) continue;
								const FString N = H.GetActor()->GetActorNameOrLabel();
								for (const TCHAR* M : Cosas) if (N.Contains(M)) return true;
							}
							return false;
						};
						while (Sube < 10 && Corta(Q))
						{
							const FVector Br2 = Q.RotateVector(V.PMuneca[s] - Sh);
							Q = QHacia(Br2, GUp, 1.f) * Q; ++Sube;
						}
						if (Sube > 0) UE_LOG(LogATMFam, Display, TEXT("ATM Familia %s mano %s: el antebrazo sube %d grados para no cortar la mesa"), *V.Id, s == 0 ? TEXT("izq") : TEXT("der"), Sube);
					}
					V.ApoyoQ[s] = Q;
				UE_LOG(LogATMFam, Display, TEXT("ATM Familia %s mano %s: lugar %.0f cm (recoge %.0f grados), sobre %s, separacion %.1f cm"), *V.Id, s == 0 ? TEXT("izq") : TEXT("der"), E0, Giro, *Sobre, Gap);
			}
		}
	}
}

FVector AATMFamilia::CabezaMundo(const FString& Id) const
{
	for (const FATMFamVida& V : Vida)
		if (V.Id == Id && V.Comp) return V.Comp->GetComponentTransform().TransformPosition(V.PCabeza + FVector(0.f, 4.f, 6.f));
	return CentroMesa + FVector(0.f, 0.f, 40.f);
}

FVector AATMFamilia::PuntoMirada(const FATMFamVida& V, const FString& Clave) const
{
	if (Clave == TEXT("yo"))
	{
		if (CamaraOjos) return CamaraOjos->GetActorLocation();
		return CentroMesa + FVector(0.f, 0.f, 45.f);
	}
	if (Clave == TEXT("plato")) return V.Comp->GetComponentTransform().TransformPosition(FVector(V.PCabeza.X, V.PCabeza.Y + 40.f, 77.f));
	if (Clave == TEXT("centro") || Clave.IsEmpty() || Clave == V.Id) return V.Comp->GetComponentTransform().TransformPosition(FVector(V.PCabeza.X, V.PCabeza.Y + 40.f, 77.f));
	return CabezaMundo(Clave);
}

float AATMFamilia::EnvolventeVoz(const FATMFamVida& V, double Ahora) const
{
	if (V.Sonido < 0 || !VozEnvInicio.IsValidIndex(V.Sonido)) return 0.f;
	const int32 k = FMath::FloorToInt(float((Ahora - V.TVoz) * V.PitchVoz * 60.0));
	if (k < 0 || k >= VozEnvCantidad[V.Sonido]) return 0.f;
	const int32 Ix = VozEnvInicio[V.Sonido] + k;
	return VozEnvolvente.IsValidIndex(Ix) ? VozEnvolvente[Ix] : 0.f;
}

void AATMFamilia::IniciarVoz(FATMFamVida& V, float Restante)
{
	const TArray<int32>* Lista = SonidosDe.Find(V.Id);
	if (!Lista || Lista->Num() == 0 || !V.Voz) return;
	// se elige una vocalizacion que entre en lo que queda de la linea (variando, sin repetir la anterior)
	TArray<int32> Buenas;
	for (int32 s : *Lista) if (VozDuracion[s] <= Restante * 1.04f && s != V.UltimoSonido) Buenas.Add(s);
	int32 S = -1;
	if (Buenas.Num())
	{
		Buenas.Sort([this](int32 a, int32 b) { return VozDuracion[a] > VozDuracion[b]; });
		const int32 Top = FMath::Min(Buenas.Num(), 4);           // entre las que mejor llenan el tiempo
		S = Buenas[V.R.RandRange(0, Top - 1)];
	}
	else
	{
		float Min = 1.e9f;
		for (int32 s : *Lista) if (VozDuracion[s] < Min && s != V.UltimoSonido) { Min = VozDuracion[s]; S = s; }
		if (S < 0) S = (*Lista)[0];
		if (VozDuracion[S] > Restante * 1.25f && Restante < 1.2f) return;   // no alcanza: mejor no empezar
	}
	float Pitch = V.R.FRandRange(0.975f, 1.03f);
	if (VozDuracion[S] > Restante) Pitch = FMath::Clamp(VozDuracion[S] / FMath::Max(0.3f, Restante), Pitch, 1.07f);
	V.Voz->SetSound(VozSonido[S]);
	V.Voz->SetPitchMultiplier(Pitch);
	V.Voz->SetVolumeMultiplier(VolVoz * V.R.FRandRange(0.9f, 1.04f));
	V.Voz->Play(0.f);
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia voz %s: %s pitch=%.2f"), *V.Id, *GetNameSafe(VozSonido[S]), Pitch);
	V.Sonido = S; V.UltimoSonido = S; V.TVoz = FPlatformTime::Seconds(); V.PitchVoz = Pitch; V.DurVoz = VozDuracion[S];
}

void AATMFamilia::ActualizarVida(float Dt, float T)
{
	if (Vida.Num() == 0) return;
	const double Ahora = FPlatformTime::Seconds();
	int32 Cur = -1, Esp = -1, Resp = -1;
	if (bComenzado)
	{
		for (int32 i = 0; i < LineaT0.Num(); ++i) if (T >= LineaT0[i] - 0.05f && T < LineaT1[i] + 0.25f) Cur = i;
		for (int32 e = 0; e < EsperaT0.Num(); ++e)
		{
			if (T >= EsperaT0[e] - 0.9f && T < EsperaRespT1[e] + 0.4f) Esp = e;
			if (Elegida.IsValidIndex(e) && Elegida[e] >= 0 && T >= EsperaT0[e] - 0.01f && T < EsperaRespT1[e] + 0.2f) Resp = e;
		}
	}
	// foco general de la mesa: quien habla; si responde el participante (o se espera su respuesta), el participante
	FString Foco;
	if (Cur >= 0 && LineaQuien.IsValidIndex(Cur) && T <= LineaT1[Cur] + 0.05f) Foco = LineaQuien[Cur];
	else if (Resp >= 0 || (Esp >= 0 && EsperaActiva >= 0)) Foco = TEXT("yo");
	else if (bComenzado && Ahora - TFocoGeneral < 2.2) Foco = FocoGeneral;   // entre frases se sostiene la atencion un momento
	if (!Foco.IsEmpty()) { if (Foco != FocoGeneral) FocoGeneral = Foco; TFocoGeneral = Ahora; }
	ActualizarVozJugador(T, Resp);
	for (FATMFamVida& V : Vida) ActualizarFamiliar(V, Dt, T, Ahora, Cur, Resp >= 0 ? 100 + Resp : Esp);
}

void AATMFamilia::ActualizarVozJugador(float T, int32 Resp)
{
	if (!AudioJugador) return;
	const double Ahora = FPlatformTime::Seconds();
	if (Resp != RespAnterior)
	{
		if (Resp >= 0) { TJugProx = Ahora + 0.18; JugUltimo = -1; }
		else if (JugSonido >= 0) { AudioJugador->FadeOut(0.25f, 0.f); JugSonido = -1; }
		RespAnterior = Resp;
	}
	if (JugSonido >= 0 && Ahora > TJugVoz + JugDur / FMath::Max(0.5f, JugPitch)) { JugSonido = -1; TJugProx = Ahora + RJug.FRandRange(0.15f, 0.35f); }
	if (Resp < 0 || JugSonido >= 0 || Ahora < TJugProx || !EsperaRespT1.IsValidIndex(Resp)) return;
	const float Rest = EsperaRespT1[Resp] - T - 0.35f;
	const TArray<int32>* Lista = SonidosDe.Find(TEXT("jugador"));
	if (!Lista || Lista->Num() == 0 || Rest < 1.0f) return;
	int32 S = -1; float Mejor = -1.f;
	for (int32 k = 0; k < 6; ++k)
	{
		const int32 c = (*Lista)[RJug.RandRange(0, Lista->Num() - 1)];
		if (c == JugUltimo) continue;
		const float d = VozDuracion[c];
		const float Puntaje = d <= Rest * 1.05f ? d : -d;
		if (Puntaje > Mejor || S < 0) { Mejor = Puntaje; S = c; }
	}
	if (S < 0) return;
	float Pitch = RJug.FRandRange(0.98f, 1.03f);
	if (VozDuracion[S] > Rest) Pitch = FMath::Clamp(VozDuracion[S] / Rest, Pitch, 1.08f);
	AudioJugador->SetSound(VozSonido[S]); AudioJugador->SetPitchMultiplier(Pitch);
	AudioJugador->SetVolumeMultiplier(VolVoz * RJug.FRandRange(0.88f, 0.98f)); AudioJugador->Play(0.f);
	JugSonido = S; JugUltimo = S; TJugVoz = Ahora; JugDur = VozDuracion[S]; JugPitch = Pitch;
	UE_LOG(LogATMFam, Display, TEXT("ATM Familia voz jugador: %s pitch=%.2f"), *GetNameSafe(VozSonido[S]), Pitch);
}

void AATMFamilia::ActualizarFamiliar(FATMFamVida& V, float Dt, float T, double Ahora, int32 Cur, int32 Esp)
{
	if (!V.Comp || !V.Anim) return;
	Dt = FMath::Clamp(Dt, 0.f, 0.05f);
	const bool bLinea = Cur >= 0 && LineaQuien.IsValidIndex(Cur);
	const bool bHabla = bLinea && LineaQuien[Cur] == V.Id && T <= LineaT1[Cur] + 0.05f;
	const bool bJugHabla = Esp >= 100;
	const int32 Escena = bLinea ? Cur : (bJugHabla ? 1000 + Esp : -1);
	const double t = Ahora + V.Fase * 37.0;

	// ---------------- foco de atencion
	FString Quiere;
	if (bHabla)
	{
		const TArray<FString> M = Partir(LineaMira.IsValidIndex(Cur) ? LineaMira[Cur] : FString(), TEXT(","));
		const float u = (T - LineaT0[Cur] + 0.3f) / FMath::Max(0.6f, LineaT1[Cur] - LineaT0[Cur]);
		Quiere = M.Num() ? M[FMath::Clamp(FMath::FloorToInt(u * M.Num()), 0, M.Num() - 1)] : FString(TEXT("yo"));
	}
	else if (!FocoGeneral.IsEmpty() && Ahora - TFocoGeneral < 2.4) Quiere = FocoGeneral;
	else
	{
		// mesa en calma: cada uno con su atencion habitual (plato o alguien cercano), nunca al vacio
		static const TCHAR* Neutro[][2] = { { TEXT("abuela"), TEXT("plato") }, { TEXT("mama"), TEXT("abuela") }, { TEXT("tio"), TEXT("plato") },
			{ TEXT("tia"), TEXT("mama") }, { TEXT("primo_chico"), TEXT("plato") }, { TEXT("primo"), TEXT("novia") }, { TEXT("novia"), TEXT("primo") } };
		Quiere = TEXT("plato");
		for (const auto& N : Neutro) if (V.Id == N[0]) { Quiere = N[1]; break; }
	}
	if (Quiere == V.Id) Quiere = TEXT("plato");
	if (Escena != V.Escena)
	{
		// nuevo acto: reacciones propias (asentir) con su tiempo
		V.Escena = Escena;
		if (bLinea && !bHabla)
		{
			const float Dur = LineaT1[Cur] - LineaT0[Cur];
			const FString Reac = ValorDe(LineaReac.IsValidIndex(Cur) ? LineaReac[Cur] : FString(), V.Id);
			if (Reac == TEXT("asiente")) V.Asentidas.Add(FVector(Ahora + Dur * V.R.FRandRange(0.45f, 0.65f), 0.8f, 5.f * V.Asiente));
			else if (Reac.StartsWith(TEXT("sonrisa")) && V.R.FRand() < 0.5f) V.Asentidas.Add(FVector(Ahora + Dur * V.R.FRandRange(0.6f, 0.85f), 0.7f, 3.f * V.Asiente));
		}
		else if (bJugHabla && V.R.FRand() < 0.45f) V.Asentidas.Add(FVector(Ahora + V.R.FRandRange(1.2f, 3.2f), 0.75f, V.R.FRandRange(2.5f, 4.5f) * V.Asiente));
	}
	if (Quiere != V.Foco)
	{
		// cambio de foco: los ojos llegan primero, la cabeza despues; cada uno con su demora
		V.Foco = Quiere;
		// v19: no todos reaccionan a la vez: la mayoria mira rapido, algunos tardan un poco y alguno sigue en lo suyo y despues cambia
		float d = 0.05f;
		if (!bHabla)
		{
			const float r = V.R.FRand();
			d = V.DemoraBase * 0.5f + (r < 0.55f ? V.R.FRandRange(0.12f, 0.45f) : r < 0.85f ? V.R.FRandRange(0.5f, 0.95f) : V.R.FRandRange(1.0f, 1.8f));
		}
		V.TOjos = Ahora + d; V.TCabeza = Ahora + d + V.R.FRandRange(0.12f, 0.35f);
	}
	if (Ahora >= V.TOjos) V.ObjOjos = V.Foco;
	if (Ahora >= V.TCabeza) V.ObjCabeza = V.Foco;
	if (V.ObjOjos.IsEmpty()) V.ObjOjos = V.Foco;
	if (V.ObjCabeza.IsEmpty()) V.ObjCabeza = V.Foco;

	// vistazos breves de quien escucha: bajar un momento al plato o apartar los ojos y volver (poco frecuentes)
	FString Cab = V.ObjCabeza, Ojo = V.ObjOjos;
	if (!bHabla && Ahora > V.TVistazo)
	{
		if (Ahora - V.TFocoCambio > 1.5 && V.R.FRand() < 0.4f)
		{
			if (V.R.FRand() < 0.45f) { V.Vistazo = TEXT("plato"); V.TVistazoFin = Ahora + V.R.FRandRange(0.7f, 1.5f); }
			else { V.AvObjYaw = V.R.FRandRange(6.f, 10.f) * (V.R.FRand() < 0.5f ? -1.f : 1.f); V.AvObjPitch = V.R.FRandRange(-6.f, -2.f); V.TAvFin = Ahora + V.R.FRandRange(0.35f, 0.8f); }
		}
		V.TVistazo = Ahora + V.R.FRandRange(5.f, 12.f);
	}
	if (V.Foco != V.Objetivo) { V.TFocoCambio = Ahora; V.Objetivo = V.Foco; V.TVistazoFin = 0.0; V.TAvFin = 0.0; }
	if (!bHabla && Ahora < V.TVistazoFin) { Cab = V.Vistazo; Ojo = V.Vistazo; }
	const bool bAv = !bHabla && Ahora < V.TAvFin;
	V.AvYaw = FMath::FInterpTo(V.AvYaw, bAv ? V.AvObjYaw : 0.f, Dt, 14.f); V.AvPitch = FMath::FInterpTo(V.AvPitch, bAv ? V.AvObjPitch : 0.f, Dt, 14.f);

	// ---------------- angulos: ojos + cabeza; el torso solo si el angulo lo pide (con limites de cuello)
	const FTransform CT = V.Comp->GetComponentTransform();
	auto Angulos = [&](const FString& K, float& Y, float& P)
	{
		const FVector d = (CT.InverseTransformPosition(PuntoMirada(V, K)) - V.PCabeza).GetSafeNormal();
		Y = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(d, GLat), FVector::DotProduct(d, GF)));
		P = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(d, GUp), -1.f, 1.f)));
		if (K != TEXT("plato")) { Y += V.OffYaw; P += V.OffPitch; }
	};
	float YC, PC, YO, PO; Angulos(Cab, YC, PC); Angulos(Ojo, YO, PO);
	const float Frac = bHabla ? 0.85f : (bJugHabla ? V.Frac * 0.9f : V.Frac);
	// v19: reparto natural del giro: los ojos llegan primero; la cabeza hasta ~50 grados respecto del pecho;
	// si hace falta mas (alguien sentado al lado), el torso acompana de a poco (nunca el cuello solo)
	const float Want = FMath::Clamp(YC * Frac + V.Y0 * (1.f - Frac), -78.f, 78.f);
	const float TorsoDes = FMath::Sign(Want) * FMath::Clamp((FMath::Abs(Want) - 26.f) * 0.5f, 0.f, 20.f);
	const float HYdes = FMath::Clamp(Want - TorsoDes, -50.f, 50.f);
	const float HPdes = FMath::Clamp(PC * 0.7f, -15.f, 12.f);
	const float W = 5.2f * V.Ritmo * V.VelCabeza * (bHabla ? 1.15f : 1.f);
	V.VYaw += (W * W * (HYdes - V.Yaw) - 2.f * W * V.VYaw) * Dt; V.VYaw = FMath::Clamp(V.VYaw, -210.f, 210.f); V.Yaw += V.VYaw * Dt;
	V.VPitch += (W * W * (HPdes - V.Pitch) - 2.f * W * V.VPitch) * Dt; V.Pitch += V.VPitch * Dt;
	const float WT = 2.6f * V.VelCabeza;
	V.VTorso += (WT * WT * (TorsoDes - V.TorsoYaw) - 2.f * WT * V.VTorso) * Dt; V.VTorso = FMath::Clamp(V.VTorso, -70.f, 70.f); V.TorsoYaw += V.VTorso * Dt;
	if (Ahora > V.TSacada) { V.SacYaw = V.R.FRandRange(-0.9f, 0.9f); V.SacPitch = V.R.FRandRange(-0.6f, 0.6f); V.TSacada = Ahora + V.R.FRandRange(0.7f, 2.6f); }
	const float EY = FMath::Clamp(YO - V.Yaw - V.TorsoYaw, -24.f, 24.f) + V.SacYaw + V.AvYaw;
	const float EP = FMath::Clamp(PO - V.Pitch, -14.f, 10.f) + V.SacPitch + V.AvPitch;
	const float ke = 1.f - FMath::Exp(-30.f * Dt);
	V.OjoYaw += (EY - V.OjoYaw) * ke; V.OjoPitch += (EP - V.OjoPitch) * ke;

	// ---------------- habla
	const float Env = EnvolventeVoz(V, Ahora);
	V.Actividad = FMath::FInterpTo(V.Actividad, bHabla ? 1.f : 0.f, Dt, bHabla ? 3.2f : 1.3f);   // al terminar, el gesto se cierra suave
	const float EnfPrev = V.Enfasis;
	V.Enfasis = FMath::FInterpTo(V.Enfasis, Env, Dt, 9.f);
	if (bHabla && V.Enfasis > 0.62f && EnfPrev <= 0.62f) V.Golpe = 1.f;
	V.Golpe = FMath::Max(0.f, V.Golpe - Dt * 3.2f);
	const float JawObj = (bHabla && V.bBoca) ? V.Boca * (Env > 0.02f ? 1.2f + 8.3f * FMath::Pow(Env, 0.85f) : 0.f) : 0.f;
	V.Mandibula = FMath::FInterpTo(V.Mandibula, JawObj, Dt, JawObj > V.Mandibula ? 28.f : 15.f);
	const bool bPregunta = bHabla && LineaTexto.IsValidIndex(Cur) && LineaTexto[Cur].TrimEnd().EndsWith(TEXT("?"));
	const float FinLinea = bHabla ? FMath::Clamp((T - (LineaT1[Cur] - 0.9f)) / 0.9f, 0.f, 1.f) : 0.f;
	const float CejasObj = bHabla ? FMath::Clamp(0.12f + 0.22f * V.Enfasis + (bPregunta ? 0.28f * FinLinea : 0.f), 0.f, 0.45f) : 0.f;
	const float CejasAnt = V.Cejas;
	V.Cejas = FMath::FInterpTo(V.Cejas, CejasObj, Dt, 6.f);
	if (FMath::Abs(V.Cejas - CejasAnt) > 0.002f || (CejasObj == 0.f && V.Cejas > 0.f && V.Cejas < 0.003f))
	{
		const float c = V.Cejas < 0.003f ? 0.f : V.Cejas;
		V.Comp->SetMorphTarget(TEXT("AK_04_BrowOuterUpLeft"), c);
		V.Comp->SetMorphTarget(TEXT("AK_05_BrowOuterUpRight"), c);
	}

	// ---------------- asentimientos y posturas (quietud la mayor parte del tiempo)
	float Nod = 0.f;
	for (int32 i = V.Asentidas.Num() - 1; i >= 0; --i)
	{
		const FVector& A = V.Asentidas[i];
		const float u = float((Ahora - A.X) / A.Y);
		if (u >= 1.f) { V.Asentidas.RemoveAt(i); continue; }
		if (u > 0.f) Nod += A.Z * FMath::Sin(PI * u) * FMath::Abs(FMath::Sin(2.f * PI * u * 0.75f + 0.4f));
	}
	if (Ahora > V.TPostura)
	{
		V.PosturaObj = FVector(V.R.FRandRange(-1.6f, 1.6f), V.R.FRandRange(-0.9f, 0.9f), V.R.FRandRange(-0.8f, 1.2f));
		V.TPostura = Ahora + V.R.FRandRange(12.f, 26.f);
	}
	V.Postura = FMath::VInterpTo(V.Postura, V.PosturaObj, Dt, 0.7f);
	if (!bHabla && Ahora > V.TManoEsc) { V.ManoEscObj = (V.ManoEscObj > 0.f) ? 0.f : V.R.FRandRange(0.4f, 0.8f); V.TManoEsc = Ahora + (V.ManoEscObj > 0.f ? V.R.FRandRange(1.2f, 2.2f) : V.R.FRandRange(10.f, 22.f)); }
	if (bHabla) V.ManoEscObj = 0.f;
	V.ManoEsc = FMath::FInterpTo(V.ManoEsc, V.ManoEscObj, Dt, 2.2f);

	// ---------------- composicion (espacio de componente)
	const float Br = FMath::Sin(2.f * PI * float(Ahora / V.Respira) + V.Fase * 6.28f);
	const float Act = V.Actividad, G = Act * V.Gesto;
	const float Inclin = 2.0f * Act * V.Energia + (bJugHabla ? 0.5f * V.Energia : 0.f);
	const float Vivo = 0.18f + 0.82f * Act;                   // quien escucha casi no se mueve
	const float mY = V.Cabeza * Vivo * (1.0f * FMath::Sin(float(t) * 0.53f + 1.3f) + 0.5f * FMath::Sin(float(t) * 1.21f + 0.2f));
	const float mP = V.Cabeza * Vivo * (0.7f * FMath::Sin(float(t) * 0.47f + 2.1f) + 0.3f * FMath::Sin(float(t) * 1.63f));
	const float mR = V.Cabeza * Vivo * (0.8f * FMath::Sin(float(t) * 0.37f + 0.7f) + 1.4f * Act * FMath::Sin(float(t) * 1.1f));
	const float Ytot = V.Yaw + mY + 1.4f * Act * FMath::Sin(float(t) * 0.9f);
	const float Ptot = V.Pitch + mP - Nod - 2.4f * V.Golpe * Act - 0.8f * Act;
	const FVector DirCab = DirYP(Ytot, Ptot);
	const FQuat QLook = QEntre(DirYP(V.Y0, 0.f), DirCab);   // desde donde ya mira la cabeza en la pose sentada
	const FQuat QRoll(DirCab, FMath::DegreesToRadians(mR));
	TArray<FQuat>& Q = V.Anim->Datos.Deltas;
	if (Q.Num() != HNum) Q.Init(FQuat::Identity, HNum);
	Q[HSpine1] = QGira(V.Postura.X * 0.6f + V.TorsoYaw * 0.5f) * QLado(V.Postura.Y * 0.6f) * QInclina(V.Postura.Z * 0.6f + 0.25f * Br + Inclin * 0.6f);
	Q[HSpine2] = QGira(V.Postura.X * 0.4f + V.TorsoYaw * 0.5f) * FQuat::Slerp(FQuat::Identity, QLook, 0.1f) * QLado(V.Postura.Y * 0.4f) * QInclina(V.Postura.Z * 0.4f - 0.55f * Br + Inclin * 0.4f);
	Q[HNeck] = FQuat::Slerp(FQuat::Identity, QLook, 0.35f);
	Q[HHead] = FQuat::Slerp(FQuat::Identity, QRoll, 0.8f) * FQuat::Slerp(FQuat::Identity, QLook, 0.55f);
	if (V.bOjos)
	{
		const FQuat QOjo = QEntre(DirCab, DirYP(Ytot + V.OjoYaw, Ptot + V.OjoPitch));
		Q[HEyeL] = QOjo; Q[HEyeR] = QOjo;
	}
	else { Q[HEyeL] = FQuat::Identity; Q[HEyeR] = FQuat::Identity; }
	Q[HJaw] = (V.bBoca && V.Mandibula > 0.01f) ? QHacia(V.PLabio - V.PMandibula, -GUp, V.Mandibula) : FQuat::Identity;
	if (V.bManos)
	{
		const float Encoge = 0.3f * (0.5f + 0.5f * Br) + (bPregunta ? 1.8f * FMath::Sin(PI * FMath::Clamp((T - LineaT0[Cur]) / 0.9f, 0.f, 1.f)) : 0.f) + 0.9f * V.Golpe * Act;
		for (int32 s = 0; s < 2; ++s)
		{
			const int32 iC = s == 0 ? HClavL : HClavR, iU = s == 0 ? HUpperL : HUpperR, iF = s == 0 ? HForeL : HForeR, iH = s == 0 ? HHandL : HHandR;
			Q[iC] = QHacia(V.PHombro[s] - V.PClav[s], GUp, Encoge);
			const bool bPrincipal = (s == V.Mano);
			const float g = (bPrincipal ? G : G * (V.Energia > 1.f ? 0.4f : 0.25f)) * V.EspacioMano[s];
			const float e = (bPrincipal ? V.ManoEsc : 0.f) * V.EspacioMano[s];
			const float Ph0 = V.FasesGesto[0] + s, Ph1 = V.FasesGesto[1] + s * 2.f, Ph2 = V.FasesGesto[2];
			const float Alza = g * (11.f + 7.f * (0.5f + 0.5f * FMath::Sin(float(t) * 1.9f * V.Ritmo + Ph0))) + 6.f * V.Golpe * g + 4.f * e;
			const float Muneca = g * (7.f + 5.f * FMath::Sin(float(t) * 2.7f * V.Ritmo + Ph1)) + 5.f * e;
			const float Codo = g * (2.5f + 1.5f * FMath::Sin(float(t) * 1.3f + Ph2));
			const float Abre = g * 6.f * FMath::Sin(float(t) * 0.9f + Ph2) + e * 2.f * FMath::Sin(float(t) * 1.7f);
			Q[iU] = ((Codo > 0.01f) ? QHacia(V.PCodo[s] - V.PHombro[s], GUp, Codo) : FQuat::Identity) * V.ApoyoQ[s];
			// v19: si el torso gira o se inclina, el brazo lo compensa para que la mano apoyada quede en su lugar
			// (quien gesticula con esa mano la mueve libre)
			{
				const float Libre = FMath::Clamp(g * 1.2f, 0.f, 1.f);
				const float TorsoPitch = V.Postura.Z + Inclin - 0.3f * Br;
				Q[iU] = QGira(-(V.Postura.X + V.TorsoYaw) * 0.85f * (1.f - Libre)) * QInclina(-TorsoPitch * 0.9f) * Q[iU];
			}
			Q[iF] = (Alza > 0.01f || FMath::Abs(Abre) > 0.01f) ? FQuat(GUp, FMath::DegreesToRadians(Abre)) * QHacia(V.PMuneca[s] - V.PCodo[s], GUp, Alza) : FQuat::Identity;
			Q[iH] = (FMath::Abs(Muneca) > 0.01f) ? QHacia(V.PDedo[s] - V.PMuneca[s], GUp, Muneca) : FQuat::Identity;
		}
	}
	V.Anim->Datos.TCara = FMath::Max(0.f, T);
	// v19: parpadeo propio (cada 2.5-6.5 s, a veces doble; mas seguido al hablar; tambien al cambiar mucho la mirada)
	{
		if (FMath::Abs(V.VYaw) > 60.f && V.ParpT < -0.5f && Ahora > V.TProxParp - 1.5 && V.R.FRand() < 0.04f) V.TProxParp = Ahora;
		if (Ahora >= V.TProxParp && V.ParpT < -0.5f)
		{
			V.ParpT = 0.f; V.bDoble = V.R.FRand() < 0.12f;
			V.TProxParp = Ahora + (bHabla ? V.R.FRandRange(2.2f, 5.f) : V.R.FRandRange(2.8f, 6.5f));
		}
		float Parp = 0.f;
		if (V.ParpT > -0.5f)
		{
			V.ParpT += Dt;
			const float u = V.ParpT;
			if (u >= 0.f)
			{
				auto S = [](float x) { x = FMath::Clamp(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); };
				Parp = u < 0.075f ? S(u / 0.075f) : u < 0.115f ? 1.f : 1.f - S((u - 0.115f) / 0.15f);
			}
			if (u > 0.27f) { if (V.bDoble) { V.bDoble = false; V.ParpT = -0.12f; } else V.ParpT = -1.f; }
		}
		V.Anim->Datos.Parpadeo = Parp;
	}

	// ---------------- voz
	const bool bSonando = V.Sonido >= 0 && Ahora < V.TVoz + V.DurVoz / FMath::Max(0.5f, V.PitchVoz);
	if (V.Sonido >= 0 && !bSonando) { V.Sonido = -1; V.TProxVoz = Ahora + V.R.FRandRange(0.12f, 0.32f); }
	// v03: si la linea tiene su propia grabacion (VozDe = "L<indice>"), se dice esa frase una sola vez, entera y sin variar el tono
	const TArray<int32>* Frase = bHabla ? SonidosDe.Find(FString::Printf(TEXT("L%d"), Cur)) : nullptr;
	if (Frase && Frase->Num() > 0)
	{
		const int32 S = (*Frase)[0];
		if (bSonidoIniciado && V.Sonido < 0 && V.UltimoSonido != S && V.Voz && T >= LineaT0[Cur] - 0.02f)
		{
			const float Rest = FMath::Max(0.3f, LineaT1[Cur] - T + 0.15f);
			const float Pitch = 1.f;   // v16: la frase grabada se dice siempre a su velocidad natural
			V.Voz->SetSound(VozSonido[S]);
			V.Voz->SetPitchMultiplier(Pitch);
			V.Voz->SetVolumeMultiplier(VolVoz);
			V.Voz->Play(0.f);
			UE_LOG(LogATMFam, Display, TEXT("ATM Familia frase %d %s: %s"), Cur, *V.Id, *GetNameSafe(VozSonido[S]));
			V.Sonido = S; V.UltimoSonido = S; V.TVoz = Ahora; V.PitchVoz = Pitch; V.DurVoz = VozDuracion[S];
		}
	}
	else if (bHabla && bSonidoIniciado && V.Sonido < 0 && Ahora >= V.TProxVoz)
	{
		const float Rest = LineaT1[Cur] - T;
		if (T >= LineaT0[Cur] + 0.06f && Rest > 0.75f) IniciarVoz(V, Rest - 0.12f);
	}
	if (!bHabla && V.Sonido >= 0 && V.Voz && !(VozDe.IsValidIndex(V.Sonido) && VozDe[V.Sonido].StartsWith(TEXT("L")) && bSonando)) { V.Voz->FadeOut(0.2f, 0.f); V.Sonido = -1; }
}

void AATMFamilia::PrepararSonido()
{
	SonidosDe.Reset();
	for (int32 s = 0; s < VozSonido.Num(); ++s)
		if (VozSonido[s] && VozDe.IsValidIndex(s) && VozDuracion.IsValidIndex(s) && VozEnvInicio.IsValidIndex(s) && VozEnvCantidad.IsValidIndex(s))
			SonidosDe.FindOrAdd(VozDe[s]).Add(s);
	for (FATMFamVida& V : Vida)
	{
		UAudioComponent* AC = NewObject<UAudioComponent>(V.Actor);
		AC->bAutoActivate = false; AC->bAutoDestroy = false;
		AC->bAllowSpatialization = true; AC->bOverrideAttenuation = true;
		FSoundAttenuationSettings& A = AC->AttenuationOverrides;
		A.bAttenuate = true; A.bSpatialize = true;
		A.AttenuationShape = EAttenuationShape::Sphere; A.AttenuationShapeExtents = FVector(450.f, 0.f, 0.f); A.FalloffDistance = 2500.f;
		AC->SetupAttachment(V.Comp, TEXT("Bip01-Head"));
		AC->RegisterComponent();
		Audios.Add(AC); V.Voz = AC;
	}
	AudioJugador = NewObject<UAudioComponent>(this);
	AudioJugador->bAutoActivate = false; AudioJugador->bAutoDestroy = false; AudioJugador->bAllowSpatialization = false; AudioJugador->bIsUISound = false;
	AudioJugador->RegisterComponent();
	RJug.Initialize(4127);
	if (Musica) AudioMusica = UGameplayStatics::CreateSound2D(this, Musica, VolMusica, 1.f, 0.f, nullptr, false, false);
	if (Ambiente) AudioAmbiente = UGameplayStatics::CreateSound2D(this, Ambiente, VolAmbiente, 1.f, 0.f, nullptr, false, false);
}

void AATMFamilia::ActualizarSonido(float Dt)
{
	if (!AudioMusica || !bSonidoIniciado || bFinalPulsado) return;
	bool bVoz = false;
	for (const FATMFamVida& V : Vida) if (V.Sonido >= 0) { bVoz = true; break; }
	if (JugSonido >= 0) bVoz = true;
	const float Obj = bVoz ? MusicaDuranteVoz : 1.f;
	const float Ant = MusicaActual;
	MusicaActual = FMath::FInterpTo(MusicaActual, Obj, Dt, bVoz ? 2.5f : 0.8f);
	if (FMath::Abs(MusicaActual - Ant) > 0.001f) AudioMusica->SetVolumeMultiplier(VolMusica * MusicaActual);
}

void AATMFamilia::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bJugadorListo) { bJugadorListo = PrepararJugador(); if (!bJugadorListo) return; PrepararInteracciones(GetWorld()->GetFirstPlayerController()); }
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && PC->WasInputKeyJustPressed(EKeys::Escape))
	{
		// v05: si esta usando algo (vaso, tenedor, zoom), Esc solo lo termina
		if (Interaccion && Interaccion->Ocupado()) Interaccion->Cerrar(false);
		else { UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false); return; }
	}
	if (!bComenzado) OnComenzar();                                // v04: arranca sola, sin boton
	if (FramesBloqueoMirada > 0 && PC)
	{
		PC->SetControlRotation(RotGuardada);
		if (--FramesBloqueoMirada == 0) { PC->SetIgnoreLookInput(false); PC->SetControlRotation(RotGuardada); }
	}
	// v05: interacciones solo con la mirada libre (nunca con preguntas en pantalla ni durante el final)
	if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("atm.Prueba"))) if (CV->GetInt() > 0 && bComenzado) Prueba(float(FPlatformTime::Seconds() - TRealInicio));
	if (Interaccion)
	{
		const bool bDisp = bInteracciones && bComenzado && !IntroFondo.IsValid() && EsperaActiva < 0 && OpcionPendiente < 0
			&& !bFinalMostrado && !bFinalPulsado && FramesBloqueoMirada == 0;
		Interaccion->PreCamara(DeltaSeconds, bDisp);
	}
	ActualizarCamara();
	if (Interaccion) Interaccion->PostCamara(DeltaSeconds);

	// HUD: aparicion suave, hover y pulsacion de las opciones
	THud += DeltaSeconds;
	if (Subtitulo.IsValid())
	{
		HudAparece = FMath::Min(1.f, HudAparece + DeltaSeconds * 5.f);
		const float a = FSuave(HudAparece);
		Subtitulo->SetRenderOpacity(a);
		Subtitulo->SetRenderTransform(FSlateRenderTransform(FVector2f(0.f, (1.f - a) * 16.f)));
	}
	for (int32 k = 0; k < HoverVal.Num(); ++k)
	{
		HoverVal[k] = FMath::FInterpTo(HoverVal[k], HoverObj.IsValidIndex(k) ? HoverObj[k] : 0.f, DeltaSeconds, 14.f);
		if (PulsoVal.IsValidIndex(k) && OpcionPendiente < 0) PulsoVal[k] = FMath::Max(0.f, PulsoVal[k] - DeltaSeconds * 5.f);
	}
	if (OpcionPendiente >= 0 && FPlatformTime::Seconds() >= TOpcionPendiente) { const int32 o = OpcionPendiente; OpcionPendiente = -1; OnOpcion(o); }

	ActualizarVida(DeltaSeconds, bComenzado ? TiempoSecuencia() : 0.f);
	if (Aud.IsValid() && bComenzado) Aud->Tick(GetWorld(), float(FPlatformTime::Seconds() - TRealInicio), DeltaSeconds);
	ActualizarSonido(DeltaSeconds);
	if (!bComenzado) return;
	const double Ahora = FPlatformTime::Seconds();

	// transicion del negro a la vista
	if (IntroFondo.IsValid())
	{
		const float A = 1.f - FSuave(float(Ahora - TRealInicio) / FMath::Max(0.05f, FundidoEntrada));
		IntroFondo->SetBorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, A));
		if (A <= 0.f) { IntroFondo.Reset(); IntroContenido.Reset(); QuitarWidget(Intro); }
	}
	if (bFinalPulsado && FinFondo.IsValid())
	{
		const float A = FSuave(float(Ahora - TRealFinal) / FundidoSalida);
		FinFondo->SetBorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, A));
		if (!bFinPantalla && Ahora - TRealFinal >= FundidoSalida + 0.25)
		{
			bFinPantalla = true;
			UE_LOG(LogATMFam, Display, TEXT("ATM_FIN_ETAPA_FAMILIA: fin de la conversacion, cierre automatico"));
			if (GLog) GLog->Flush();
			UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false);
			return;
		}
	}

	float T = TiempoSecuencia();
	// esperas de respuesta: bucle exacto mientras no haya eleccion
	for (int32 e = 0; e < EsperaT0.Num(); ++e)
	{
		if (Elegida[e] >= 0) continue;
		if (T >= EsperaT0[e] - 0.001f && T < EsperaRespT1[e] + 0.5f)
		{
			if (EsperaActiva != e && TUltimo <= EsperaT1[e] + 0.05f) MostrarOpciones(e);
			if (T >= EsperaT1[e]) { const float NT = EsperaT0[e] + FMath::Fmod(T - EsperaT1[e], EsperaT1[e] - EsperaT0[e]); IrA(NT); T = NT; }
		}
	}
	// v16: ritmo mas agil (se saltea el silencio muerto que queda despues de cada frase)
	T = Agilizar(T);
	// bucle final hasta que se pulse el boton
	if (T >= BotonFinalT && !bFinalMostrado) { bFinalMostrado = true; OcultarSubtitulo(); OnFinal(); }   // v04: sin boton final
	if (!bFinalPulsado && T >= BucleFinalT1) { const float NT = BucleFinalT0 + FMath::Fmod(T - BucleFinalT1, BucleFinalT1 - BucleFinalT0); IrA(NT); T = NT; }

	// subtitulos
	if (EsperaActiva < 0 && !bFinalMostrado)
	{
		int32 Cur = -1;
		for (int32 i = 0; i < LineaT0.Num(); ++i) if (T >= LineaT0[i] && T < LineaT1[i] + 0.35f) Cur = i;
		// respuesta elegida: visible hasta el final de su tramo de lectura
		int32 Resp = -1;
		for (int32 e = 0; e < EsperaT0.Num(); ++e) if (Elegida[e] >= 0 && T >= EsperaT0[e] - 0.01f && T < EsperaRespT1[e]) Resp = e;
		if (Resp >= 0)
		{
			if (LineaVisible != -100 - Resp)
			{
				int32 k = -1, idx = -1;
				for (int32 i = 0; i < OpcionTexto.Num(); ++i) if (OpcionEspera[i] == Resp && ++k == Elegida[Resp]) { idx = i; break; }
				if (idx >= 0) MostrarSubtitulo(NombreParticipante, OpcionTexto[idx]);
				LineaVisible = -100 - Resp;
			}
		}
		else if (Cur >= 0)
		{
			if (LineaVisible != Cur) { MostrarSubtitulo(LineaNombre[Cur], LineaTexto[Cur]); LineaVisible = Cur; }
		}
		else if (LineaVisible != -1) { OcultarSubtitulo(); LineaVisible = -1; }
	}
	// momentos de la conversacion (para notificaciones futuras)
	for (int32 m = 0; m < MomentoT.Num(); ++m)
	{
		if (!MomentosEmitidos.Contains(m) && T >= MomentoT[m])
		{
			MomentosEmitidos.Add(m);
			TSharedPtr<FJsonObject> D = MakeShared<FJsonObject>(); D->SetStringField(TEXT("momento"), MomentoId[m]);
			Registrar(TEXT("momento"), D);
			UE_LOG(LogATMFam, Display, TEXT("ATM_FAMILIA_MOMENTO %s t=%.2f"), *MomentoId[m], T);
		}
	}
	TUltimo = T;
}

// ======================================================================== ritmo de la conversacion (v16)
float AATMFamilia::Agilizar(float T)
{
	if (!bAgilizar || !bComenzado || IntroFondo.IsValid() || EsperaActiva >= 0 || OpcionPendiente >= 0 || bFinalMostrado || bFinalPulsado) return T;
	// equivalente a OnAudioFinished: mientras suene cualquier voz (familiar o participante) no se adelanta nada
	for (const FATMFamVida& V : Vida) if (V.Voz && V.Voz->IsPlaying()) return T;
	if (AudioJugador && AudioJugador->IsPlaying()) return T;
	const double Ahora = FPlatformTime::Seconds();
	auto Saltar = [&](float Dest, const TCHAR* Motivo) -> float
	{
		if (Dest <= T + 0.15f) return T;
		UE_LOG(LogATMFam, Display, TEXT("ATM Familia ritmo: %s %.2f -> %.2f (se ahorran %.2f s)"), Motivo, T, Dest, Dest - T);
		IrA(Dest);
		return Dest;
	};
	// 1) respuesta del participante: queda en pantalla el tiempo de leerla y sigue la conversacion
	for (int32 e = 0; e < EsperaT0.Num(); ++e)
	{
		if (!Elegida.IsValidIndex(e) || Elegida[e] < 0 || T < EsperaT0[e] - 0.01f || T >= EsperaRespT1[e]) continue;
		int32 Letras = 0, k = -1;
		for (int32 i = 0; i < OpcionTexto.Num(); ++i) if (OpcionEspera[i] == e && ++k == Elegida[e]) { Letras = OpcionTexto[i].Len(); break; }
		const float Lectura = FMath::Clamp(Letras * LecturaRespPorLetra, LecturaRespMin, LecturaRespMax);
		if (!TElegidaReal.IsValidIndex(e) || Ahora - TElegidaReal[e] < Lectura) return T;
		return Saltar(EsperaRespT1[e] - 0.05f, TEXT("respuesta leida"));
	}
	// 2) entre frases: la ultima frase empezada ya termino de decirse (duracion real de su grabacion)
	int32 Ult = -1;
	for (int32 i = 0; i < LineaT0.Num(); ++i) if (LineaT0[i] <= T) Ult = i;
	if (Ult < 0 || T < LineaT0[Ult] + 0.3f) return T;
	float Dur = LineaT1[Ult] - LineaT0[Ult];
	if (const TArray<int32>* F = SonidosDe.Find(FString::Printf(TEXT("L%d"), Ult))) if (F->Num() > 0 && VozDuracion.IsValidIndex((*F)[0])) Dur = FMath::Min(Dur, VozDuracion[(*F)[0]]);
	if (T < LineaT0[Ult] + Dur + 0.05f) return T;
	// proximo momento de la conversacion y la pausa que le corresponde
	float Prox = TNumericLimits<float>::Max(), Pausa = PausaNormal;
	if (LineaT0.IsValidIndex(Ult + 1))
	{
		Prox = LineaT0[Ult + 1];
		FString A, B, R;
		const bool bCambio = LineaId.IsValidIndex(Ult + 1) && LineaId[Ult].Split(TEXT("_"), &A, &R) && LineaId[Ult + 1].Split(TEXT("_"), &B, &R) && A != B;
		if (bCambio) Pausa = PausaCambioTema;
	}
	for (int32 e = 0; e < EsperaT0.Num(); ++e)
		if (EsperaT0[e] > LineaT0[Ult] && EsperaT0[e] < Prox) { Prox = EsperaT0[e]; Pausa = PausaPregunta; }
	if (BotonFinalT > LineaT0[Ult] && BotonFinalT < Prox) { Prox = BotonFinalT; Pausa = PausaFinal; }
	if (Prox == TNumericLimits<float>::Max()) return T;
	// nunca se pasa por encima de una espera de respuesta sin contestar
	for (int32 e = 0; e < EsperaT0.Num(); ++e) if (Elegida.IsValidIndex(e) && Elegida[e] < 0 && EsperaT0[e] > T && EsperaT0[e] < Prox - Pausa) return T;
	return Saltar(Prox - Pausa, TEXT("pausa"));
}

// ======================================================================== interacciones de entorno (v05)
void AATMFamilia::PrepararInteracciones(APlayerController* PC)
{
	if (!bInteracciones || !PC || !CamaraOjos) return;
	Interaccion = NewObject<UATMInteraccion>(this, TEXT("ATM_Interaccion"));
	Interaccion->MatResalte = MatResalte;
	Interaccion->AvisoAbajo = AvisoAbajo;
	for (const FATMInteractivoCfg& Cfg : Interactivos)
	{
		AActor* A = Cfg.Actor;
		if (!A) continue;
		UATMInteractivo* C = A->FindComponentByClass<UATMInteractivo>();
		if (!C) { C = NewObject<UATMInteractivo>(A, TEXT("ATM_Interactivo")); C->RegisterComponent(); A->AddInstanceComponent(C); }
		C->Datos = Cfg.Datos; C->Acompanan = Cfg.Acompanan;
		Interaccion->Registrar(C);
	}
	// v17: reloj de pared (trae su propia interaccion "MIRAR RELOJ")
	for (TActorIterator<AATMReloj> It(GetWorld()); It; ++It)
		if (UATMInteractivo* C = It->FindComponentByClass<UATMInteractivo>()) Interaccion->Registrar(C);
	for (AActor* A : IgnorarTraza) Interaccion->IgnorarEnTraza(A);
	Interaccion->IgnorarEnTraza(CuerpoCabeza);
	Interaccion->IgnorarEnTraza(CamaraOjos);
	Interaccion->Iniciar(PC, CamaraOjos, FovOjos, FuenteMedia, FuenteBold);
}

// recorrido automatico para probar (atm.Prueba 1): vaso varias veces, tenedor hasta el limite, zoom a cada familiar
void AATMFamilia::Prueba(float Tr)
{
	if (!Interaccion || !CamaraOjos) return;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("atm.Prueba"))) if (CV->GetInt() == 3)
	{
		// v19 auditoria: responde sola, sin interacciones; la camara alterna entre la mesa entera y quien habla, con capturas
		if (!Aud.IsValid())
		{
			Aud = MakeShared<FATMAuditoria>();
			for (FATMFamVida& V : Vida) Aud->Agregar(V.Comp, V.Id);
			if (CuerpoCabeza) Aud->Ignorar.Add(CuerpoCabeza);
		}
		if (EsperaActiva >= 0)
		{
			if (TPruebaEspera <= 0.0) TPruebaEspera = FPlatformTime::Seconds() + 2.5;
			else if (FPlatformTime::Seconds() >= TPruebaEspera)
			{
				TPruebaEspera = 0.0;
				for (int32 i = 0; i < OpcionEspera.Num(); ++i) if (OpcionEspera[i] == EsperaActiva) { OnOpcion(i); break; }
			}
		}
		const double Ahora = FPlatformTime::Seconds();
		const float T = TiempoSecuencia();
		int32 Cur = -1; for (int32 i = 0; i < LineaT0.Num(); ++i) if (T >= LineaT0[i] && T <= LineaT1[i]) Cur = i;
		FVector Obj = CentroMesa + FVector(40.f, 0.f, 25.f);
		if (AudVista % 2 == 1 && Cur >= 0 && LineaQuien.IsValidIndex(Cur)) Obj = CabezaMundo(LineaQuien[Cur]) - FVector(0.f, 0.f, 25.f);
		if (PC && EsperaActiva < 0 && FramesBloqueoMirada == 0) PC->SetControlRotation((Obj - CamaraOjos->GetActorLocation()).Rotation());
		if (Ahora >= TAudFoto) { TAudFoto = Ahora + 1.6; AudVista++; bAudPendiente = true; }
		if (bAudPendiente && Ahora >= TAudFoto - 0.6)
		{
			bAudPendiente = false;
			const FString Quien = (Cur >= 0 && LineaQuien.IsValidIndex(Cur)) ? LineaQuien[Cur] : FString(TEXT("nadie"));
			const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_Auditoria") / TEXT("familia") / FString::Printf(TEXT("%03d_%05.1f_%s_%s.png"), PruebaFoto++, T, AudVista % 2 ? TEXT("habla") : TEXT("mesa"), *Quien);
			FScreenshotRequest::RequestScreenshot(Ruta, false, false);
			FString Pos;
			for (FATMFamVida& V : Vida) if (V.Comp)
			{
				FVector2D A, B;
				if (PC && PC->ProjectWorldLocationToScreen(V.Comp->GetSocketLocation(TEXT("Bip01-Head")), A) && PC->ProjectWorldLocationToScreen(V.Comp->GetSocketLocation(TEXT("Bip01-Pelvis")), B))
					Pos += FString::Printf(TEXT(" %s=%.0f,%.0f,%.0f,%.0f"), *V.Id, A.X, A.Y, B.X, B.Y);
			}
			UE_LOG(LogATMFam, Display, TEXT("ATM_AUD foto %s t=%.2f%s"), *FPaths::GetCleanFilename(Ruta), T, *Pos);
		}
		return;
	}
	// el guion de la prueba se detiene mientras hay una pregunta en pantalla (ahi las interacciones estan apagadas a proposito)
	{
		static float TrAnterior = -1.f, TrGuion = 0.f;
		const float Dt = TrAnterior < 0.f ? 0.f : FMath::Max(0.f, Tr - TrAnterior);
		TrAnterior = Tr;
		if (EsperaActiva < 0 && OpcionPendiente < 0) TrGuion += Dt;
		Tr = TrGuion;
	}
	// si aparece una pregunta, se responde sola (la primera opcion) para que la prueba siga
	if (EsperaActiva >= 0)
	{
		if (TPruebaEspera <= 0.0) TPruebaEspera = FPlatformTime::Seconds() + 2.5;
		else if (FPlatformTime::Seconds() >= TPruebaEspera)
		{
			TPruebaEspera = 0.0;
			for (int32 i = 0; i < OpcionEspera.Num(); ++i) if (OpcionEspera[i] == EsperaActiva) { UE_LOG(LogATMFam, Display, TEXT("ATM_PRUEBA responde espera %d"), EsperaActiva); OnOpcion(i); break; }
		}
	}
	auto Punto = [&](int32 i) -> FVector
	{
		if (!Interactivos.IsValidIndex(i) || !Interactivos[i].Actor) return FVector::ZeroVector;
		UATMInteractivo* C = Interactivos[i].Actor->FindComponentByClass<UATMInteractivo>();
		return C ? C->PuntoObjetivo() : Interactivos[i].Actor->GetActorLocation();
	};
	if (PruebaObj >= 0 && PC && (!Interaccion->Ocupado() || Interaccion->Observando()) && EsperaActiva < 0)
		PC->SetControlRotation((Punto(PruebaObj) - CamaraOjos->GetActorLocation()).Rotation());
	auto Foto = [&](const FString& Nombre)
	{
		const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_PruebaFamilia") / FString::Printf(TEXT("%02d_%s.png"), PruebaFoto++, *Nombre);
		FScreenshotRequest::RequestScreenshot(Ruta, true, false);
		UE_LOG(LogATMFam, Display, TEXT("ATM_PRUEBA foto %s t=%.2f fov=%.1f ocupado=%d espera=%d"), *Nombre, Tr, CamaraOjos->GetCameraComponent()->FieldOfView, Interaccion->Ocupado() ? 1 : 0, EsperaActiva);
	};
	// indices: 0 vaso, 1 tenedor, 2.. familiares
	struct FPaso { float T; int32 Que; int32 Obj; const TCHAR* Nombre; };   // Que: 0 mirar, 2 E, 5 foto, 7 dejar de mirar (gira)
	static TArray<FPaso> Guion;
	if (Guion.Num() == 0)
	{
		Guion = {
			{ 3.0f, 0, 0, TEXT("") }, { 3.6f, 5, 0, TEXT("vaso_aviso") }, { 4.0f, 2, 0, TEXT("") }, { 4.7f, 5, 0, TEXT("vaso_levanta") },
			{ 5.5f, 5, 0, TEXT("vaso_toma_a") }, { 6.0f, 5, 0, TEXT("vaso_toma_b") }, { 8.6f, 5, 0, TEXT("vaso_vuelto") },
			{ 9.0f, 2, 0, TEXT("") }, { 10.6f, 5, 0, TEXT("vaso_toma_2") }, { 13.6f, 2, 0, TEXT("") }, { 18.2f, 5, 0, TEXT("vaso_vuelto_3") },
			{ 19.0f, 0, 1, TEXT("") }, { 19.6f, 5, 0, TEXT("tenedor_aviso") }, { 20.0f, 2, 0, TEXT("") }, { 20.5f, 5, 0, TEXT("tenedor_sube") },
			{ 20.75f, 5, 0, TEXT("tenedor_pincha") }, { 21.35f, 5, 0, TEXT("tenedor_a_boca") }, { 21.9f, 5, 0, TEXT("tenedor_boca") }, { 23.3f, 5, 0, TEXT("tenedor_vuelto") },
			{ 24.0f, 2, 0, TEXT("") }, { 28.0f, 2, 0, TEXT("") }, { 32.0f, 2, 0, TEXT("") }, { 32.5f, 5, 0, TEXT("tenedor_cuarta_vez") },
		};
		float t = 34.f;
		for (int32 k = 2; k < Interactivos.Num(); ++k)
		{
			Guion.Add({ t, 0, k, TEXT("") }); Guion.Add({ t + 0.6f, 5, k, TEXT("persona_aviso") }); Guion.Add({ t + 1.0f, 2, k, TEXT("") });
			Guion.Add({ t + 1.8f, 5, k, TEXT("persona_zoom") }); Guion.Add({ t + 2.4f, 2, k, TEXT("") }); Guion.Add({ t + 3.0f, 5, k, TEXT("persona_salio") });
			t += 3.6f;
		}
		Guion.Add({ t, 7, -1, TEXT("") });
	}
	while (PruebaPaso < Guion.Num() && Tr >= Guion[PruebaPaso].T)
	{
		const FPaso P = Guion[PruebaPaso++];
		const FString Nombre = (P.Obj >= 2 && Interactivos.IsValidIndex(P.Obj) && Interactivos[P.Obj].Actor) ? FString(P.Nombre) + TEXT("_") + Interactivos[P.Obj].Actor->GetActorNameOrLabel() : FString(P.Nombre);
		switch (P.Que)
		{
		case 0: PruebaObj = P.Obj; break;
		case 2: Interaccion->Simular(EKeys::E); break;
		case 5: Foto(Nombre); break;
		case 7: PruebaObj = -1; break;
		}
	}
}
