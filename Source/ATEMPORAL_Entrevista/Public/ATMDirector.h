// ATEMPORAL - Etapa Trabajo: director de la experiencia (reemplaza al director Python del editor; funciona en el ejecutable).
// - v15: interacciones de entorno (vaso, entrevistador, portfolio, turno) con un sistema reutilizable (ATMInteraccion).
//   Solo mientras el participante espera sentado; se cierran solas antes del final. No cambian la historia.
// - v14: sin introduccion ni botones. Arranca en negro, funde a la escena y la experiencia empieza sola.
//   Al terminar: fundido a negro y la aplicacion se cierra sola (ATM_FIN_ETAPA_TRABAJO en el log, para el HUB).
// - Transicion breve del negro a la vista en primera persona; la Level Sequence ATM_Secuencia arranca recien ahi.
// - Camara en los ojos del cuerpo del participante; mirada guiada solo durante la entrada; despues, mirada libre con el mouse.
// - Parpadeos y mensaje final (capa de post proceso via MPC_ATM); boton "Continuar" con cursor visible al final.
// - Vida de los personajes (sin tocar la secuencia): cada personaje muestra una copia de su malla que toma la pose de la
//   secuencia y le suma miradas, parpadeos, respiracion, quietud en los idles y fundidos cortos entre animaciones (ATMTrabVida).
// - Interfaz con el sistema visual de Familia (Poppins y boton pildora), en el azul de Trabajo.
// - v12: musica de oficina bajita (en bucle) y pasos que suenan cuando un pie animado se apoya.
// - v11: caminata con peso (pies plantados, talon-punta, IK de rodillas, pelvis y brazos) y arranque/frenado graduales
//   sobre la misma trayectoria de la secuencia (ATMTrabVida). Cada personaje con su propio andar.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Input/Reply.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/SlateDelegates.h"
#include "ATMInteraccion.h"
#include "ATMDirector.generated.h"

class ALevelSequenceActor;
class ACameraActor;
class ASkeletalMeshActor;
class UMaterialParameterCollection;
class SWidget;
class SBorder;
class USkeletalMeshComponent;
class UATMTrabAnim;
class USoundBase;
class UAudioComponent;
class USoundAttenuation;
class UStaticMesh;
class UMaterialInterface;

// deteccion de pisadas a partir de los pies animados (sonido de pasos)
struct FATMPisada
{
	bool bIni = false;
	FVector Prev[2];
	float Piso[2] = { 0.f, 0.f }, Alto[2] = { 0.f, 0.f }, VMax[2] = { 0.f, 0.f }, PrevH[2] = { 0.f, 0.f }, TUlt[2] = { -10.f, -10.f };
};

// estado de vida de cada personaje (solo en ejecucion)
struct FATMVidaPj
{
	TWeakObjectPtr<ASkeletalMeshActor> Actor;
	TWeakObjectPtr<USkeletalMeshComponent> Fuente, Visible;
	TWeakObjectPtr<UATMTrabAnim> Anim;
	bool bEntrevistador = false;
	FVector FrenteC = FVector(0.f, 1.f, 0.f), LadoC = FVector(1.f, 0.f, 0.f);
	FRandomStream R;
	TArray<int32> Segs;                     // indices en SegAnim/SegT0/SegT1, ordenados por inicio
	// caracter (distinto en cada uno)
	float Frac = 0.7f, EspMin = 5.f, EspMax = 12.f, WCabeza = 7.f, Ladeo0 = 0.f, RespFreq = 0.25f, RespFase = 0.f, Retraso = 0.3f;
	FVector Reposo = FVector::ZeroVector;     // punto de reposo de la mirada (relativo al cuerpo: adelante, lado, alto)
	// estado
	int32 Estado = -1; float TEstado = 0.f;
	FVector Mira = FVector::ZeroVector; float FracAhora = 0.7f;
	int32 Evento = -1; float TEventoIni = 0.f, TEventoFin = -1.f; bool bEventoOjos = false; bool bEventoActivo = false;
	int32 Vistazo = -1; FVector VistazoP = FVector::ZeroVector; float TVistazoFin = -1.f, TProxVistazo = 0.f;
	float TProxParp = 0.f, ParpT = -1.f; bool bDoble = false;
	float TProxPostura = 0.f, TProxSacada = 0.f, TProxCabeceo = 0.f, CabeceoT = -1.f;
	FVector2D Sacada = FVector2D::ZeroVector;
	FVector Postura = FVector::ZeroVector, PosturaObj = FVector::ZeroVector;
	float HY = 0.f, HYv = 0.f, HP = 0.f, HPv = 0.f, EY = 0.f, EYv = 0.f, EP = 0.f, EPv = 0.f, TorsoS = 0.f, TorsoV = 0.f;
	float Peso = 0.f, Calma = 0.f, Mand = 0.f, Mezcla = 0.25f;
	float UltYaw = 0.f, UltPitch = 0.f;
	// andar (v11): tramos en los que camina o gira, y si ya se leyo su trayectoria de la secuencia
	TArray<FVector2D> VentanasAndar;
	bool bRutaLista = false; float TProxRuta = 0.f;
	FATMPisada Pisada;
};

UCLASS()
class ATEMPORAL_ENTREVISTA_API AATMDirector : public AActor
{
	GENERATED_BODY()

public:
	AATMDirector();
	virtual void Tick(float DeltaSeconds) override;

	// ---- referencias de la escena
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") TObjectPtr<ALevelSequenceActor> Secuencia;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") TObjectPtr<ACameraActor> CamaraOjos;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") TObjectPtr<ASkeletalMeshActor> CuerpoCabeza;   // malla completa (sombra) con el hueso de la cabeza
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") TObjectPtr<UMaterialParameterCollection> MPC;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") FName HuesoCabeza = TEXT("Bip01-Head");

	// ---- datos del guion (cuadro a cuadro, 30 fps)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") float Fps = 30.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") float TSentado = 8.8f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") float TMensaje = 142.7f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") float Duracion = 150.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> Rumbo;        // rumbo del participante (grados, ejes de Blender)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> MiradaYaw;    // mirada guiada (relativa al rumbo)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> MiradaPitch;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Guion") TArray<float> Parpadeo;     // 0 = abiertos, 1 = cerrados

	// ---- mirada libre
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float YawMin = -115.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float YawMax = 115.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float PitchMin = -72.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float PitchMax = 40.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") FVector OjosOffset = FVector(8.6f, 0.f, 9.9f);
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Mirada") float FovOjos = 82.f;

	// ---- textos
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FText TextoIntro;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FText TextoComenzar;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Textos") FText TextoContinuar;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL") float FundidoEntrada = 1.0f;

	// ---- interfaz (mismo sistema que Familia, color de Trabajo)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interfaz") TObjectPtr<UObject> FuenteMedia;    // UFontFace Poppins Medium
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interfaz") TObjectPtr<UObject> FuenteBold;     // UFontFace Poppins Bold
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interfaz") FLinearColor Acento = FLinearColor::FromSRGBColor(FColor(0, 69, 212));
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interfaz") FLinearColor AcentoHover = FLinearColor::FromSRGBColor(FColor(0, 52, 168));

	// ---- vida de los personajes
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") bool bVida = true;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") TArray<TObjectPtr<ASkeletalMeshActor>> Personajes;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") TArray<int32> SegActor;     // personaje de cada tramo de animacion de la secuencia
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") TArray<FName> SegAnim;      // nombre corto (Sentado_Idle, Caminar, Conversa...)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") TArray<float> SegT0;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") TArray<float> SegT1;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") FVector PuertaOficina = FVector(116.f, -488.f, 150.f);
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") FVector PuertaEntrada = FVector(-8.f, -60.f, 150.f);
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") float ParpSupGrados = 34.f;   // cierre del parpado superior
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") float ParpInfGrados = 9.f;    // cierre del parpado inferior
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") float PruebaParpadeo = -1.f;  // >= 0 fija el parpadeo (solo para ajustar)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Vida") float LimiteOficinaY = -520.f;   // y menor = oficina

	// ---- sonido (v12): musica de oficina bajita y pasos
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TObjectPtr<USoundBase> Musica;                  // musica de oficina, en bucle
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float VolMusica = 0.022f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float MusicaDuranteMensaje = 0.6f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<TObjectPtr<USoundBase>> Pasos;           // variantes de pisada
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float VolPasos = 0.12f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float VolPasosJugador = 0.09f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float FiltroOficina = 1800.f;   // pasos del otro lado de la pared de la oficina (Hz)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<TObjectPtr<AActor>> Puertas;          // hojas de puerta que mueve la secuencia
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<TObjectPtr<USoundBase>> PuertaAbrir;    // picaporte + apertura
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<TObjectPtr<USoundBase>> PuertaCerrar;   // la hoja empieza a cerrarse
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") TArray<TObjectPtr<USoundBase>> PuertaCierre;   // termina de cerrar (golpe + pestillo)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Sonido") float VolPuerta = 0.18f;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> AudioMusica;
	UPROPERTY(Transient) TObjectPtr<USoundAttenuation> AtenPasos;

	// ---- interacciones de entorno (v15)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") bool bInteracciones = true;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TArray<FATMInteractivoCfg> Interactivos;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TArray<TObjectPtr<AActor>> IgnorarTraza;     // cuerpo del participante, vidrios
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") float TFinInteracciones = 139.f;             // desde aca el entrevistador viene hacia el participante
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") float InteraccionesDesde = 1.2f;            // segundos despues de sentarse
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TObjectPtr<UMaterialInterface> MatResalte;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TObjectPtr<UMaterialInterface> MatPagina;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TObjectPtr<UStaticMesh> MallaPlano;
	// papel sobre las rodillas: aparece al sentarse, apoyado sobre los muslos (sigue al cuerpo)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TObjectPtr<AActor> EnRodillas;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") TObjectPtr<ASkeletalMeshActor> CuerpoRodillas;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") float RodillasFrac = 0.55f;    // 0 cadera .. 1 rodilla
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") float RodillasAlto = 7.5f;     // sobre el hueso del muslo (cm)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") float RodillasGiro = 6.f;      // giro leve del papel (grados)
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Interacciones") float RodillasLado = 0.f;      // 0 entre las dos piernas .. 1 sobre la pierna derecha
	UPROPERTY(Transient) TObjectPtr<UATMInteraccion> Interaccion;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	bool PrepararJugador();
	void ActualizarCamara(float Ts);
	void SetMPC(FName Nombre, float Valor);
	float Muestra(const TArray<float>& A, float Ts) const;
	float TiempoSecuencia() const;
	FReply OnComenzar();
	void IniciarFinal();
	FReply OnContinuar();
	void MostrarContinuar();
	void QuitarWidget(TSharedPtr<SWidget>& W);
	FSlateFontInfo Fuente(UObject* Cara, float Tam, const ANSICHAR* Estilo) const;
	TSharedRef<SWidget> BotonAtemporal(const FText& Texto, FOnClicked Click, float Tam);
	void PrepararVida();
	void ActualizarVida(float Ts, float Dt);
	int32 EstadoDe(const FATMVidaPj& P, float Ts) const;
	FVector OjosDe(const FATMVidaPj& P) const;
	void Pisadas(USkeletalMeshComponent* C, FATMPisada& S, FRandomStream& R, float Ts, float Dt, bool bJugador, bool bActivo);
	FATMPisada PisadaJugador; FRandomStream RPasos = FRandomStream(4711); int32 UltPaso = -1; int32 NumPasos = 0;
	float MusicaNivel = 1.f;
	struct FATMPuertaSon { FQuat Cerrada = FQuat::Identity; float Ang = 0.f; bool bIni = false, bCerrarSonado = false; };
	TArray<FATMPuertaSon> PuertaEst;
	void SonidoPuertas(float Dt);
	void Sonar(const TArray<TObjectPtr<USoundBase>>& Lista, const FVector& Donde, float Vol);
	void PrepararRuta(FATMVidaPj& P);
	void PrepararInteracciones(APlayerController* PC);
	void PonerEnRodillas();
	bool bEnRodillas = false;
	bool bSecuenciaEnPausa = false;
	void Prueba(float Ts, float Dt);              // atm.Prueba 1: recorrido automatico de las interacciones (solo para probar)
	void PruebaReloj(float Ts);
	void PruebaAuditoria(float Ts);               // atm.Prueba 3 (v19): auditoria de animacion (capturas + control de huesos)
	TSharedPtr<class FATMAuditoria> Aud; float TAudFoto = 0.f; float TAudFoto4 = 0.f; int32 AudPj = -1; int32 AudPaso = 0;                   // atm.Prueba 2 (v16): reloj de pared, zoom, que siga andando y que lo demas funcione
	int32 PruebaPaso = 0; float PruebaT = 0.f; FVector PruebaMira = FVector::ZeroVector; bool bPruebaMira = false; int32 PruebaFoto = 0; int32 PruebaObj = 0; float PruebaGiro = 0.f;

	TArray<FATMVidaPj> Vida;
	// diagnostico (atm.Diag 1/2): camara lateral que sigue a quien camina + registro de pies, rodillas y pelvis
	UPROPERTY(Transient) TObjectPtr<ACameraActor> CamDiag;
	FString Diag; int32 IDiag = -1; float TDiagFin = -10.f, TDiagGuardado = 0.f; FVector CamDiagPos = FVector::ZeroVector;
	void Diagnostico(float Ts, float Dt);
	int32 IEntrevistador = -1;
	int32 TurnoHabla = 0; float TProxTurno = 0.f;    // oficina: 0 habla el entrevistador, 1 el candidato
	float TVidaAnterior = -1.f;

	bool bJugadorListo = false;
	bool bComenzado = false;
	bool bMiradaLibre = false;
	bool bFinMostrado = false;
	bool bContinuado = false;
	bool bEnding = false;          // el final arranco (no se dispara dos veces)
	bool bSaliendo = false;        // ya se pidio cerrar la aplicacion
	double TRealFinal = -1.0;
	float FundidoSalida = 1.2f;
	double TRealInicio = 0.0;
	double TRealFinEscena = -1.0;
	double TRealContinuar = 0.0;
	float FundidoT = 0.f;

	TSharedPtr<SWidget> Intro;
	TSharedPtr<SBorder> IntroFondo;
	TSharedPtr<SWidget> IntroContenido;
	TSharedPtr<SWidget> Continuar;
	TSharedPtr<SWidget> Salida;
	TSharedPtr<SBorder> SalidaFondo;
};
