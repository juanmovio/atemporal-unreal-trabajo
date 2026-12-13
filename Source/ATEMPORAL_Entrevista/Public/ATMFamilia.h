// ATEMPORAL - Etapa Familia: director de la experiencia (misma base que AATMDirector de Trabajo, sin modificarlo).
// - v05: interacciones de entorno (comer con el tenedor, tomar agua, mirar de cerca a cada familiar) con el mismo
//   sistema de Trabajo (ATMInteraccion). Solo cuando no hay preguntas en pantalla; nada de la conversacion cambia.
// - v04: sin introduccion ni boton final. Arranca en negro, funde al almuerzo y la conversacion empieza sola.
//   Al terminar la conversacion: fundido a negro y la aplicacion se cierra sola (ATM_FIN_ETAPA_FAMILIA en el log, para el HUB).
// - Participante ya sentado: camara en los ojos del cuerpo completo; mirada libre con el mouse (limites de persona sentada).
// - Conversacion guionada en una Level Sequence; las esperas de respuesta son bucles exactos que se repiten
//   hasta que el participante elige (cursor visible, mirada suspendida conservando la orientacion).
// - HUD de Atemporal (globo crema con borde rosa, etiqueta con el nombre, opciones largas), respuestas registradas,
//   boton final "Almorce con mi familia" y pantalla de finalizacion.
// - Vida de la conversacion: los familiares respiran, miran a quien habla, asienten, gesticulan al hablar y mueven
//   la mandibula con su voz (vocalizaciones humanas ininteligibles). Musica tranquila y ambiente de almuerzo muy bajos.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Input/Reply.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/SlateDelegates.h"
#include "ATMInteraccion.h"
#include "ATMFamilia.generated.h"

class ALevelSequenceActor;
class ACameraActor;
class ASkeletalMeshActor;
class USkeletalMeshComponent;
class UAudioComponent;
class USoundBase;
class UAnimSequenceBase;
class UATMFamAnim;
class SWidget;
class SBorder;
class STextBlock;
class SVerticalBox;
class SBox;
class UMaterialInterface;
class UStaticMesh;

// estado de cada familiar (vida procedural sobre la pose sentada)
struct FATMFamVida
{
	ASkeletalMeshActor* Actor = nullptr;
	USkeletalMeshComponent* Comp = nullptr;
	UATMFamAnim* Anim = nullptr;
	UAudioComponent* Voz = nullptr;
	FString Id;
	FRandomStream R;
	// caracter
	float Energia = 1.f, Gesto = 1.f, Cabeza = 1.f, Ritmo = 1.f, Boca = 1.f, Asiente = 1.f;
	// huesos de referencia (espacio de componente)
	FVector PCabeza = FVector::ZeroVector, POjoL = FVector::ZeroVector, POjoR = FVector::ZeroVector, PMandibula = FVector::ZeroVector, PLabio = FVector::ZeroVector;
	FVector PClav[2], PHombro[2], PCodo[2], PMuneca[2], PDedo[2];
	bool bOjos = false, bBoca = false, bManos = false;
	int32 Mano = 1;
	// mirada
	FString Objetivo, Vistazo;
	double TVistazo = 0.0, TVistazoFin = 0.0, TCambio = 0.0;
	float Demora = 0.4f;
	float Yaw = 0.f, Pitch = 0.f, VYaw = 0.f, VPitch = 0.f;
	float OjoYaw = 0.f, OjoPitch = 0.f, SacYaw = 0.f, SacPitch = 0.f;
	double TSacada = 0.0;
	// cuerpo
	float Respira = 4.f, Fase = 0.f;
	FVector Postura = FVector::ZeroVector, PosturaObj = FVector::ZeroVector;
	double TPostura = 0.0;
	TArray<FVector> Asentidas;            // (t0, duracion, amplitud) en tiempo real
	double TAsentir = 0.0;
	int32 LineaReaccion = -1;
	// manos en reposo
	double TManoEsc = 0.0; float ManoEsc = 0.f, ManoEscObj = 0.f;
	// habla
	int32 Linea = -1;
	float Actividad = 0.f, Mandibula = 0.f, Enfasis = 0.f, Cejas = 0.f, Golpe = 0.f;
	float FasesGesto[3] = { 0.f, 0.f, 0.f };
	// voz
	int32 Sonido = -1;
	double TVoz = 0.0, TProxVoz = 0.0;
	float PitchVoz = 1.f, DurVoz = 0.f;
	int32 UltimoSonido = -1;
	// atencion (v03): ojos primero, cabeza despues, cada uno con su demora y su desvio
	float OffYaw = 0.f, OffPitch = 0.f, Frac = 0.7f, DemoraBase = 0.2f, VelCabeza = 1.f;
	FString Foco, ObjOjos, ObjCabeza;
	double TOjos = 0.0, TCabeza = 0.0, TFocoCambio = 0.0;
	float TorsoYaw = 0.f, VTorso = 0.f;
	float AvYaw = 0.f, AvPitch = 0.f, AvObjYaw = 0.f, AvObjPitch = 0.f; double TAvFin = 0.0;
	int32 Escena = -1;   // ultimo "acto" (linea o respuesta) al que reacciono
	float Y0 = 0.f;      // hacia donde mira la cabeza en la pose sentada (grados, respecto del frente del cuerpo)
	// v19: parpadeo propio de cada uno (desfasado, a veces doble, y al cambiar mucho la mirada)
	double TProxParp = 0.0; float ParpT = -1.f; bool bDoble = false;
	float EspacioMano[2] = { 1.f, 1.f };   // v19: cuanto puede gesticular cada mano sin invadir al vecino (0..1)
	FQuat ApoyoQ[2] = { FQuat::Identity, FQuat::Identity };   // v19: ajuste fijo del brazo (recoger la mano del vecino / apoyarla en la mesa)
};

UCLASS()
class ATEMPORAL_ENTREVISTA_API AATMFamilia : public AActor
{
	GENERATED_BODY()

public:
	AATMFamilia();
	virtual void Tick(float DeltaSeconds) override;

	// ---- escena
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") TObjectPtr<ALevelSequenceActor> Secuencia;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") TObjectPtr<ACameraActor> CamaraOjos;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") TObjectPtr<ASkeletalMeshActor> CuerpoCabeza;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") FName HuesoCabeza = TEXT("Bip01-Head");

	// ---- mirada (yaw base = hacia donde mira el cuerpo sentado, en grados de Unreal)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float YawBase = 0.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float PitchInicial = -8.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float YawMin = -110.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float YawMax = 110.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float PitchMin = -70.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float PitchMax = 40.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") FVector OjosOffset = FVector(8.6f, 0.f, 9.9f);
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float FovOjos = 82.f;

	// ---- guion (segundos de la secuencia)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> LineaT0;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> LineaT1;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> LineaNombre;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> LineaTexto;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> LineaId;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> EsperaT0;       // inicio del bucle de espera (aparecen las opciones)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> EsperaT1;       // fin del bucle
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> EsperaRespT1;   // hasta cuando se lee la respuesta elegida
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> EsperaId;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> OpcionTexto;  // todas las opciones, en orden
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<int32> OpcionEspera;   // a que espera pertenece cada opcion
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") float BotonFinalT = 110.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") float BucleFinalT0 = 110.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") float BucleFinalT1 = 114.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> MomentoT;       // momentos identificados (para notificaciones futuras)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> MomentoId;
	// direccion de la conversacion (del mismo guion: quien habla, a quien mira, como reaccionan los demas)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> LineaQuien;   // id del familiar que habla
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> LineaMira;    // "primo_chico,yo"
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> LineaReac;    // "tio:asiente,novia:sonrisa"
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<FString> EsperaMira;   // "abuela:yo,tia:plato,..."

	// ---- familiares
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Familia") TArray<TObjectPtr<ASkeletalMeshActor>> Familiares;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Familia") TArray<FString> FamiliarId;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Familia") bool bVidaFamiliares = true;

	// ---- sonido
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<TObjectPtr<USoundBase>> VozSonido;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<FString> VozDe;             // id del familiar de cada sonido
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<float> VozDuracion;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<int32> VozEnvInicio;        // envolvente (60 por segundo) para la boca
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<int32> VozEnvCantidad;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<float> VozEnvolvente;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TObjectPtr<USoundBase> Musica;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TObjectPtr<USoundBase> Ambiente;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float VolVoz = 0.9f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float VolMusica = 0.13f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float VolAmbiente = 0.25f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float MusicaDuranteVoz = 0.6f;    // la musica baja apenas cuando alguien habla

	// ---- HUD
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|HUD") TObjectPtr<UObject> FuenteMedia;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|HUD") TObjectPtr<UObject> FuenteSemi;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|HUD") TObjectPtr<UObject> FuenteBold;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|HUD") float AnchoHUD = 1560.f;

	// ---- textos
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FText TextoIntro;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FText TextoComenzar;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FText TextoBotonFinal;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FText TextoFin;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FString NombreParticipante = TEXT("Vos");
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") float FundidoEntrada = 1.2f;
	// ---- ritmo de la conversacion (v16): se recortan los silencios muertos entre frases, sin tocar las voces.
	// Nunca se adelanta con una voz sonando (espera a que termine el audio de verdad) y nunca se corta una frase.
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") bool bAgilizar = true;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") float PausaNormal = 0.75f;        // entre intervenciones
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") float PausaCambioTema = 1.3f;     // estudios -> trabajo -> amor
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") float PausaPregunta = 1.2f;       // antes de que aparezcan las opciones
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") float PausaFinal = 1.8f;          // antes del cierre
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") float LecturaRespMin = 1.8f;      // la respuesta elegida queda en pantalla
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") float LecturaRespPorLetra = 0.045f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Ritmo") float LecturaRespMax = 3.4f;
	// ---- interacciones de entorno (v05)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") bool bInteracciones = true;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TArray<FATMInteractivoCfg> Interactivos;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TArray<TObjectPtr<AActor>> IgnorarTraza;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TObjectPtr<UMaterialInterface> MatResalte;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") float AvisoAbajo = 330.f;       // por encima de los subtitulos
	UPROPERTY(Transient) TObjectPtr<UATMInteraccion> Interaccion;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") FLinearColor ColorAcento = FLinearColor(0.80f, 0.13f, 0.33f, 1.f);   // rosa (lineal)

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	bool PrepararJugador();
	void ActualizarCamara();
	float TiempoSecuencia() const;
	void IrA(float T);
	void MostrarSubtitulo(const FString& Nombre, const FString& Texto);
	void OcultarSubtitulo();
	void MostrarOpciones(int32 Espera);
	FReply OnOpcion(int32 Indice);
	FReply OnOpcionClick(int32 Indice);
	FReply OnComenzar();
	FReply OnFinal();
	void MostrarBotonFinal();
	void ModoCursor(bool bCursor);
	void Registrar(const FString& Evento, TSharedPtr<class FJsonObject> Datos);
	void GuardarRegistro();
	void QuitarWidget(TSharedPtr<SWidget>& W);

	// HUD
	FSlateFontInfo Fuente(UObject* Cara, float Tam, const ANSICHAR* Estilo) const;
	TSharedRef<SWidget> BotonAtemporal(const FText& Texto, FOnClicked Click, float Tam);
	int32 PreguntaDeEspera(int32 Espera) const;

	// vida de los familiares
	void PrepararVida();
	void ActualizarVida(float Dt, float T);
	void ActualizarFamiliar(FATMFamVida& V, float Dt, float T, double Ahora, int32 Cur, int32 Esp);
	FVector PuntoMirada(const FATMFamVida& V, const FString& Clave) const;
	FVector CabezaMundo(const FString& Id) const;
	void IniciarVoz(FATMFamVida& V, float Restante);
	float EnvolventeVoz(const FATMFamVida& V, double Ahora) const;
	void PrepararSonido();
	void ActualizarSonido(float Dt);

	bool bJugadorListo = false;
	bool bComenzado = false;
	bool bFinalMostrado = false;
	bool bFinalPulsado = false;
	bool bFinPantalla = false;       // ya se pidio cerrar la aplicacion
	float FundidoSalida = 1.2f;
	double TRealInicio = 0.0;
	double TRealFinal = 0.0;
	int32 EsperaActiva = -1;          // espera con opciones visibles
	TArray<int32> Elegida;            // indice elegido por espera (-1 = sin responder)
	TArray<float> TElegida;
	TArray<double> TElegidaReal;      // v16: cuando se eligio (reloj real) para dar tiempo de lectura
	float Agilizar(float T);          // v16: recorta la pausa muerta si ya no suena nadie
	TSet<int32> MomentosEmitidos;
	int32 LineaVisible = -2;
	float TUltimo = 0.f;
	int32 FramesBloqueoMirada = 0;   // tras elegir: se descartan los primeros deltas del mouse (sin saltos)
	FRotator RotGuardada = FRotator::ZeroRotator;

	// HUD (Slate)
	TSharedPtr<SWidget> Intro;
	TSharedPtr<SBorder> IntroFondo;
	TSharedPtr<SWidget> IntroContenido;
	TSharedPtr<SWidget> Subtitulo;     // contenedor inferior del HUD (globo + opciones)
	TSharedPtr<SWidget> Globo;
	TSharedPtr<STextBlock> SubNombre;
	TSharedPtr<STextBlock> SubTexto;
	TSharedPtr<SVerticalBox> CajaOpciones;
	TSharedPtr<SWidget> Opciones;      // marcador: hay opciones visibles
	TSharedPtr<SWidget> BotonFinal;
	TSharedPtr<SWidget> Fin;
	TSharedPtr<SBorder> FinFondo;
	TSharedPtr<SWidget> FinContenido;
	TArray<float> HoverObj, HoverVal, PulsoVal;
	TArray<int32> OpcionVisibleIndice;
	int32 OpcionPendiente = -1;
	double TOpcionPendiente = 0.0;
	float THud = 0.f;
	float HudAparece = 1.f;
	TSharedPtr<class FJsonObject> RegistroJson;
	TArray<TSharedPtr<class FJsonValue>> RegistroEventos;

	// vida y sonido
	TArray<FATMFamVida> Vida;
	TMap<FString, TArray<int32>> SonidosDe;
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> CarasGuardadas;
	UPROPERTY(Transient) TArray<TObjectPtr<UAudioComponent>> Audios;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> AudioMusica;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> AudioAmbiente;
	float MusicaActual = 0.f;
	// voz del participante (v03)
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> AudioJugador;
	int32 JugSonido = -1, JugUltimo = -1; double TJugVoz = 0.0, TJugProx = 0.0; float JugDur = 0.f, JugPitch = 1.f;
	int32 RespAnterior = -1;
	FString FocoGeneral; double TFocoGeneral = 0.0;
	FRandomStream RJug;
	void ActualizarVozJugador(float T, int32 Resp);
	bool bSonidoIniciado = false;
	void PrepararInteracciones(APlayerController* PC);
	void Prueba(float Tr);
	int32 PruebaPaso = 0; int32 PruebaObj = -1; int32 PruebaFoto = 0; double TPruebaEspera = 0.0;
	TSharedPtr<class FATMAuditoria> Aud; double TAudFoto = 0.0; int32 AudVista = 0; bool bAudPendiente = false;   // v19: atm.Prueba 3
	FVector CentroMesa = FVector::ZeroVector;
};
