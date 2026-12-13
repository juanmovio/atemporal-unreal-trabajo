// ATEMPORAL - Etapa Trabajo: capa de "vida" sobre la animacion de la secuencia.
// La secuencia LS_Trabajo_V4 sigue moviendo a los personajes como siempre (malla original, ahora invisible).
// Una copia visible de cada malla toma esa pose y le suma: fundidos entre animaciones, idle mas quieto,
// mirada con ojos -> cabeza -> torso, respiracion, parpadeo, asentimientos y boca.
// v11 (caminata): mientras camina o gira, piernas, pelvis, torso y brazos salen de un andar con pies plantados en el
// mundo (talon -> planta -> punta, rodillas por IK con direccion natural, transferencia de peso) y la copia visible
// recorre la misma trayectoria de la secuencia con arranque y frenado graduales (mismos tiempos de inicio y fin).
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Misc/FrameRate.h"
#include "BonePose.h"
#include "ATMTrabVida.generated.h"

class USkeletalMeshComponent;
class UMovieScene3DTransformSection;
class UMovieSceneSequencePlayer;

// caracter del andar de cada persona (variaciones humanas, no caricatura)
struct FATMAndarCaracter
{
	float Zancada = 1.f;        // largo de paso relativo
	float Brazos = 14.f;        // amplitud del braceo (grados)
	float AsimBrazo = 1.f;      // brazo izquierdo / derecho
	float Codo = 14.f;          // flexion extra del codo al bracear (grados)
	float Inclina = 1.5f;       // inclinacion del tronco hacia adelante al caminar (grados)
	float Encorvado = 0.f;      // tronco alto un poco mas cerrado (grados)
	float GiroPelvis = 4.f;     // rotacion de la pelvis (grados)
	float CaidaPelvis = 2.f;    // caida de la cadera del lado en el aire (grados)
	float Rebote = 1.6f;        // subida y bajada de la pelvis (cm)
	float Vaiven = 1.6f;        // desplazamiento lateral del peso (cm)
	float Punta = 6.f;          // pies apenas abiertos (grados)
	float Ancho = 0.85f;        // separacion de los pies respecto de la de pie
	float Despeje = 5.5f;       // altura del pie en el aire (cm)
	float RetrasoBrazo = 0.08f; // los brazos siguen al cuerpo con un poco de retraso (s)
	float Talon = 13.f;         // punta arriba al apoyar el talon (grados)
	float Despegue = 22.f;      // talon arriba al despegar (grados)
	int32 Semilla = 1;
};

// lo que el director decide en el hilo de juego, cuadro a cuadro
struct FATMTrabDatos
{
	float CabezaYaw = 0.f, CabezaPitch = 0.f;   // hacia donde quiere mirar la cara (grados; 0 = frente del cuerpo)
	float OjoYaw = 0.f, OjoPitch = 0.f;         // hacia donde miran los ojos
	float Torso = 0.f;                           // giro extra del torso (solo si el angulo lo pide)
	float PesoMirada = 0.f;                      // 0 = manda la animacion, 1 = manda la mirada
	float Calma = 0.f;                           // cuanto se aquieta el idle de la animacion (0..1)
	FVector Postura = FVector::ZeroVector;       // giro, lado, inclinacion del tronco (grados)
	float Respira = 0.f;                         // -1..1
	float Cabeceo = 0.f;                         // asentimiento (grados, positivo = hacia abajo)
	float Ladeo = 0.f;                           // inclinacion lateral de la cabeza (grados)
	float Parpadeo = 0.f;                        // 0 abiertos .. 1 cerrados
	float Mandibula = 0.f;                       // apertura de boca (grados)
	float ParpSup = 34.f, ParpInf = 9.f;          // grados de cierre de los parpados
	float Mezcla = 0.22f;                        // duracion del fundido al cambiar de animacion (s)
	FTransform Mundo = FTransform::Identity;     // transformacion del componente
	// andar
	float Andar = 0.f;                           // 1 = camina o gira (piernas, pelvis y brazos del andar)
	float Previa = 0.f;                          // 0..1: lo llamaron, el cuerpo se prepara para levantarse
	float GapAsiento = -1.f;                     // v22: altura de la pelvis de la animacion sobre el asiento (cm; -1 = sin dato)
	bool bHabla = false;                         // v22: esta hablando (el pecho y los hombros acompanan apenas)
	FATMAndarCaracter Car;
	static constexpr int32 NFut = 8;             // trayectoria futura del cuerpo (cada 0.1 s) para ubicar los pasos
	FTransform Fut[NFut];
	bool bFut = false;
};

// un pie del andar (en el mundo)
struct FATMPie
{
	FVector P = FVector::ZeroVector;    // punto del suelo bajo el tobillo
	float Yaw = 0.f;                    // rumbo del pie (grados, mundo)
	bool bApoyo = true;
	FVector P0 = FVector::ZeroVector, PT = FVector::ZeroVector;
	float Yaw0 = 0.f, YawT = 0.f, Th0 = 0.f;
	float TIni = 0.f, Dur = 0.4f, TApoyo = -10.f, Alto = 5.f;
	float Th = 0.f;                     // inclinacion del pie (+ punta arriba / - talon arriba)
	float Var = 1.f, VarLat = 0.f;      // variacion propia de cada paso
};

USTRUCT()
struct ATEMPORAL_ENTREVISTA_API FATMTrabProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FATMTrabProxy() {}
	FATMTrabProxy(UAnimInstance* InInstance) : FAnimInstanceProxy(InInstance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	FATMTrabDatos D;
	TArray<FTransform> Fuente;                  // pose local de la secuencia (indices de malla)
	TArray<int32> Padre;                        // padre de cada hueso (indices de malla)
	TArray<FTransform> Ref;                     // pose de referencia local
	float Dt = 1.f / 30.f;
	bool bListo = false;

	// huesos (indices de malla)
	int32 IRaiz = INDEX_NONE, IPelvis = INDEX_NONE, ISpine = INDEX_NONE, ISpine1 = INDEX_NONE, ISpine2 = INDEX_NONE, INeck = INDEX_NONE, IHead = INDEX_NONE;
	int32 IOjo[2] = { INDEX_NONE, INDEX_NONE }, IParpSup[2] = { INDEX_NONE, INDEX_NONE }, IParpInf[2] = { INDEX_NONE, INDEX_NONE };
	int32 IJaw = INDEX_NONE, ILabio = INDEX_NONE;
	TArray<int32> Activos, Calmables;           // huesos que miden actividad / que se aquietan
	FVector Frente = FVector(0.f, 1.f, 0.f), Lado = FVector(1.f, 0.f, 0.f);
	float PitchCaraRef = 0.f;

	// estado entre cuadros
	TArray<FTransform> PrevFuente, PrevSalida, Filtrada, Foto;
	FVector PrevPelvisMundo = FVector::ZeroVector;
	FTransform PrevMundo = FTransform::Identity;
	float TFundido = 10.f, DurFundido = 0.22f;
	float Actividad = 0.f, CalmaS = 0.f, AngPromedio = 0.f;
	bool bTieneHistoria = false;
	// v19: limite de velocidad de pecho / cuello / cabeza (nunca un salto de un cuadro: giros humanos, no instantaneos)
	FQuat PrevLim[3] = { FQuat::Identity, FQuat::Identity, FQuat::Identity };
	bool bPrevLim = false;
	// v20: manos que se hunden en los muslos (bolsillos, manos en el regazo): correccion suave por lado
	FVector CorrMano[2] = { FVector::ZeroVector, FVector::ZeroVector };
	int32 IDedoMano[2] = { INDEX_NONE, INDEX_NONE };
	// v22: capa correctiva de postura (calibrada por personaje): pelvis, columna, claviculas, brazos y piernas con IK
	void Postura(FCSPose<FCompactPose>& CS, const FBoneContainer& BC, bool bTeleport);
	void ManosIK(FCSPose<FCompactPose>& CS, const FBoneContainer& BC);
	bool bParams = false;
	float PTilt = 9.f, PFlex[3] = { 2.5f, 4.f, 4.f }, PCuello = 2.f, PClav[2] = { 4.5f, 4.5f }, PProt[2] = { 3.f, 3.f };
	float PRodilla = 0.f, PCodo = 13.f, PCodoAsim = 1.f, PLadoSent = 1.f, PFase = 0.f, PPeriodo = 11.f, PManoAdel = 1.5f, PHombroAsim = 0.f;
	float SentS = 0.f, QuietoS = 1.f, ParadoS = 0.f, HundirS = 0.f, HablaS = 0.f, Reloj22 = 0.f;
	bool bObjMano = false;
	FTransform ObjMano[2];                      // a donde tiene que quedar cada mano (lo que la animacion tocaba)
	float WObjMano = 0.f;

	// ---------- andar (v11)
	void Andar(TArray<FTransform>& Out);
	int32 IMuslo[2] = { INDEX_NONE, INDEX_NONE }, IPant[2] = { INDEX_NONE, INDEX_NONE }, IPie[2] = { INDEX_NONE, INDEX_NONE }, IDedo[2] = { INDEX_NONE, INDEX_NONE };
	int32 IClav[2] = { INDEX_NONE, INDEX_NONE }, IBrazo[2] = { INDEX_NONE, INDEX_NONE }, IAntebrazo[2] = { INDEX_NONE, INDEX_NONE }, IMano[2] = { INDEX_NONE, INDEX_NONE };
	bool bPiernas = false;
	FVector Izq = FVector(1.f, 0.f, 0.f);       // lado izquierdo del personaje (espacio de componente)
	float L1[2] = { 45.f, 45.f }, L2[2] = { 42.f, 42.f };
	float AltTobillo = 9.f, AdelPunta = 13.f, AltPunta = 2.f, AtrasTalon = 4.f, MedioAncho = 10.f, PelvisRefZ = 95.f;
	FVector BisagraMuslo[2], BisagraPant[2], EjeMuslo[2], EjePant[2], EjePie[2], LadoPie[2];
	bool bBisagra = false;
	// pose de pie de referencia (se toma cuando esta parado y quieto)
	bool bFoto = false, bFotoProv = false;
	FTransform RefPelvis = FTransform::Identity; float RefMusloZ = 50.f;
	bool bAltSrc = false, bAltPie = false;      // altura real del tobillo apoyado, aprendida de la animacion
	float PrevTobZ[2] = { 0.f, 0.f };
	FTransform FotoPelvis = FTransform::Identity;
	TArray<FTransform> FotoBrazos;              // clavicula, brazo, antebrazo, mano (x2), locales
	FATMPie Pies[2];
	float WAndar = 0.f, Reloj = 0.f, TUltPaso = -10.f, TProxDespegue = 0.f, Rapidez = 0.f, Acel = 0.f, Mover = 0.f, GBrazo = 0.f, Hundir = 0.f, PreviaS = 0.f;
	int32 Lider = 0;                            // ultimo pie en apoyar (0 izq, 1 der)
	float TPasoAct = 0.55f;
	FVector PrevRaiz = FVector::ZeroVector;
	bool bAndarIni = false, bPasoArranque = true;
	FRandomStream RA;
};

// tramo de caminata de la secuencia: [A,B]; TA/TD = arranque/frenado; G1 = fin del giro que sigue (si hay)
struct FATMTramo { float A = 0.f, B = 0.f, TA = 0.f, TD = 0.f, G1 = -1.f; FQuat QFin = FQuat::Identity; };

UCLASS(Transient, NotBlueprintable)
class ATEMPORAL_ENTREVISTA_API UATMTrabAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	TWeakObjectPtr<USkeletalMeshComponent> Fuente;   // malla movida por la secuencia
	FATMTrabDatos Datos;

	// trayectoria de la secuencia (la misma pista de transformacion; solo se lee) y tramos de caminata
	TWeakObjectPtr<UMovieScene3DTransformSection> Pista;
	TWeakObjectPtr<UMovieSceneSequencePlayer> Reproductor;
	FFrameRate ResTick;
	TArray<FATMTramo> Tramos;
	float Arranque = 0.6f, Frenado = 0.7f;           // segundos de aceleracion / desaceleracion (caracter)
	bool bRuta = false;
	FTransform RaizEn(float T) const;                // transformacion del actor segun la secuencia en T
	FTransform RaizVisible(float T) const;           // misma trayectoria, con arranque/frenado graduales y giro anticipado
	void PrepararTramos(const TArray<FVector2D>& Caminatas, const TArray<FVector2D>& Giros);
	float TiempoActual() const;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FATMTrabProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete static_cast<FATMTrabProxy*>(InProxy); }
};
