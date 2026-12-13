// ATEMPORAL - Etapa Trabajo (v15): interacciones de entorno en primera persona.
// Sistema general y reutilizable:
//   - IATMInteractuable: interfaz (PuedeInteractuar / TextoInteraccion / Interactuar).
//   - UATMInteractivo: componente que se agrega a cualquier actor del nivel y lo vuelve interactivo
//     (que accion hace, texto, distancia, sonidos, paginas...). No hace falta un Blueprint por objeto.
//   - UATMInteraccion: el lado del jugador. Mira desde la camara de los ojos, elige el objeto centrado
//     (con linea de vista por Line Trace), muestra un texto chico "[E] ..." y ejecuta la accion.
// Las acciones no tocan la historia: solo mueven el objeto delante de la camara, cambian el FOV o suenan.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Components/ActorComponent.h"
#include "Fonts/SlateFontInfo.h"
#include "InputCoreTypes.h"
#include "ATMInteraccion.generated.h"

class UATMInteractivo;
class UATMInteraccion;
class USoundBase;
class UTexture2D;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UPrimitiveComponent;
class USceneComponent;
class ACameraActor;
class APlayerController;
class SWidget;
class STextBlock;

UENUM(BlueprintType)
enum class EATMAccion : uint8
{
	Beber,       // agarrar el vaso, tomar un trago y dejarlo
	Observar,    // acercamiento suave (FOV) hacia el objetivo; E vuelve
	Hojear,      // levantar una carpeta y pasar paginas (A / D), E o Esc cierra
	Leer,        // acercar una hoja unos segundos y devolverla
	Mirar,       // acercar un objeto chico unos segundos y devolverlo
	Cafe,        // levantarse, ir a la cafetera, prepararse un cafe y volver a sentarse (todo animado)
	Comer        // tenedor: plato -> porcion -> boca -> vuelve exacto a su lugar
};

// datos de un objeto interactivo (los mismos para el componente y para la configuracion del director)
USTRUCT(BlueprintType)
struct FATMInteractivoDatos
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") EATMAccion Accion = EATMAccion::Mirar;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") FText Texto;                 // "AGARRAR VASO"
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") float Distancia = 160.f;     // cm desde los ojos
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") float Radio = 12.f;         // cuanto puede estar descentrado (cm)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") FName Socket;                // punto a mirar en una malla animada
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") bool bResaltar = true;       // brillo muy leve al mirarlo
	// objeto en la mano: posicion relativa a la camara (adelante, derecha, arriba) y rotacion relativa
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") FVector Sostener = FVector(30.f, 0.f, -8.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") FRotator RotSostener = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") FVector Acercar = FVector(12.f, 0.f, -3.f);      // Beber: junto a la boca
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") FRotator RotAcercar = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") float Segundos = 4.5f;  // Leer / Mirar: cuanto queda delante
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") bool bVertical = false; // la rotacion sigue solo el giro de la cabeza (un vaso no se inclina al mirar abajo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") float PitchMirada = -10.f; // al levantar el objeto la mirada sube suave a esta inclinacion
	// Observar
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Observar") float FovZoom = 66.f;
	// Hojear
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Paginas") TArray<TObjectPtr<UTexture2D>> Paginas;   // la primera es la tapa
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Paginas") TObjectPtr<UTexture2D> Dorso;              // reverso de las hojas / interior de la tapa
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Paginas") FVector2D TamPagina = FVector2D(29.f, 41.f); // cm
	// sonidos (sutiles, diegeticos)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Sonido") TArray<TObjectPtr<USoundBase>> SonidoTomar;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Sonido") TArray<TObjectPtr<USoundBase>> SonidoAccion;  // trago / pagina
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Sonido") TArray<TObjectPtr<USoundBase>> SonidoDejar;
	// v16: contacto intermedio (Comer: el tenedor toca el plato al pinchar; Beber: el agua se mueve al levantar el vaso)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Sonido") TArray<TObjectPtr<USoundBase>> SonidoExtra;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Sonido") float Volumen = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Sonido") TArray<TObjectPtr<USoundBase>> SonidoPasos;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Sonido") TArray<TObjectPtr<USoundBase>> SonidoMaquina;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") bool bActivoAlInicio = true;      // si no, se habilita despues (el cafe, cuando llega a la mesita)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") bool bDesaparecer = false;        // despues de tomarlo ya no esta
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") int32 MaxUsos = 0;                // 0 = sin limite
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Mano") bool bConservarRotacion = false; // en la mano queda derecho como estaba sobre la mesa (vaso)
	// Comer (tenedor): ejes reales de la malla y punto de la comida
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Comer") FVector EjePuntas = FVector(1.f, 0.f, 0.f);  // eje local hacia los dientes
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Comer") FVector EjeArriba = FVector(0.f, 0.f, 1.f);  // eje local hacia arriba (lado concavo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Comer") float LargoPunta = 8.f;                      // del pivote a la punta (cm)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Comer") FVector PuntoComida = FVector::ZeroVector;   // donde pincha (mundo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Comer") TObjectPtr<UStaticMesh> MallaBocado;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Comer") TObjectPtr<UMaterialInterface> MatBocado;
	// Cafe: recorrido de los ojos (de pie), mirada frente a la maquina y el vasito
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") TArray<FVector> Ruta;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") FRotator MiradaDestino = FRotator(-28.f, 180.f, 0.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") float Velocidad = 120.f;    // cm/s
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") TObjectPtr<AActor> Vasito;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") FVector VasitoBajoPico = FVector::ZeroVector;   // centro del vasito (mundo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") FVector VasitoMesa = FVector::ZeroVector;      // centro del vasito al volver (mundo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") TArray<TObjectPtr<AActor>> Ocultar;           // el cuerpo sentado mientras camina
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") FVector Pico = FVector::ZeroVector;            // salida del cafe (mundo)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") TObjectPtr<UStaticMesh> MallaLiquido;          // disco de 1 cm de radio
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") TObjectPtr<UStaticMesh> MallaChorro;           // cilindro de 1 cm que cuelga
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") float VasoAlto = 9.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") float VasoRadioAbajo = 2.45f;   // por dentro
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") float VasoRadioArriba = 3.45f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion|Cafe") float CafeNivel = 6.8f;         // hasta donde se llena (cm)
};

// configuracion en el director: que actor del nivel es interactivo y con que datos
USTRUCT(BlueprintType)
struct FATMInteractivoCfg
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") TObjectPtr<AActor> Actor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") TArray<TObjectPtr<AActor>> Acompanan;   // se mueven con el (agua del vaso)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaccion") FATMInteractivoDatos Datos;
};

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UATMInteractuable : public UInterface { GENERATED_BODY() };

class ATEMPORAL_ENTREVISTA_API IATMInteractuable
{
	GENERATED_BODY()
public:
	// se puede usar ahora (ademas de estar habilitadas las interacciones)
	virtual bool PuedeInteractuar(const UATMInteraccion* Jugador) const { return true; }
	// texto corto del aviso: "AGARRAR VASO"
	virtual FText TextoInteraccion() const { return FText::GetEmpty(); }
	// el jugador apreto E mirandolo
	virtual void Interactuar(UATMInteraccion* Jugador) {}
	// punto que hay que mirar
	virtual FVector PuntoObjetivo() const { return FVector::ZeroVector; }
};

UCLASS(ClassGroup = (ATEMPORAL), meta = (BlueprintSpawnableComponent))
class ATEMPORAL_ENTREVISTA_API UATMInteractivo : public UActorComponent, public IATMInteractuable
{
	GENERATED_BODY()
public:
	UATMInteractivo();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ATEMPORAL") FATMInteractivoDatos Datos;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ATEMPORAL") TArray<TObjectPtr<AActor>> Acompanan;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ATEMPORAL") bool bHabilitado = true;

	virtual bool PuedeInteractuar(const UATMInteraccion* Jugador) const override { return bHabilitado; }
	virtual FText TextoInteraccion() const override { return Datos.Texto; }
	virtual void Interactuar(UATMInteraccion* Jugador) override;
	virtual FVector PuntoObjetivo() const override;

	void Resaltar(bool bSi, UMaterialInterface* Mat);
	bool bResaltado = false;
	int32 Usos = 0;
};

// estado del jugador frente a las interacciones (lo maneja el director de Trabajo)
UCLASS()
class ATEMPORAL_ENTREVISTA_API UATMInteraccion : public UObject
{
	GENERATED_BODY()
public:
	enum class EEstado : uint8 { Libre, Beber, Observar, Hojear, Leer, Cafe, Comer };

	void Iniciar(APlayerController* InPC, ACameraActor* InCam, float InFov, UObject* FuenteMedia, UObject* FuenteBold);
	void Registrar(UATMInteractivo* C) { if (C) Lista.AddUnique(C); }
	void IgnorarEnTraza(AActor* A) { if (A) Ignorar.AddUnique(A); }

	// antes de mover la camara: entrada, eleccion del objeto, estado
	void PreCamara(float Dt, bool bDisponible);
	// despues de mover la camara: objeto en la mano, FOV, aviso
	void PostCamara(float Dt);
	bool Ocupado() const { return Estado != EEstado::Libre; }
	bool Observando() const { return Estado == EEstado::Observar; }
	bool EnCafe() const { return Estado == EEstado::Cafe; }
	void Cerrar(bool bRapido);          // devuelve todo a su lugar (Esc, evento importante)
	void Finalizar();                   // fin de la escena: quita el aviso y deja todo como estaba

	// prueba automatica: como si se apretara esa tecla en el proximo cuadro
	void Simular(const FKey& K) { Simulada = K; bSimulada = true; }
	bool bSimEste = false;   // la tecla simulada vale solo para un cuadro
	void TiempoRestante(float S) { Restante = S; }
	float AvisoAbajo = 150.f;      // distancia del aviso al borde de abajo (Familia lo sube para no tapar los subtitulos)
	// lo llaman los componentes
	void EmpezarAccion(UATMInteractivo* C);

	UPROPERTY() TObjectPtr<UMaterialInterface> MatResalte;
	UPROPERTY() TObjectPtr<UMaterialInterface> MatPagina;
	UPROPERTY() TObjectPtr<UStaticMesh> MallaPlano;

private:
	TWeakObjectPtr<APlayerController> PC;
	TWeakObjectPtr<ACameraActor> Cam;
	float FovBase = 82.f, FovActual = 82.f;
	TArray<TWeakObjectPtr<UATMInteractivo>> Lista;
	TArray<TWeakObjectPtr<AActor>> Ignorar;
	float Restante = 1000.f;
	// cafe
	TArray<TWeakObjectPtr<USkeletalMeshComponent>> Gente;
	TArray<float> RutaAcum; float RutaLen = 0.f, CafeS = 0.f, CafeVel = 0.f, CafeYaw = 0.f, TPaso = 0.f, PasoDist = 0.f;
	FVector VasitoOff = FVector::ZeroVector; FTransform VasitoOrigen; FTransform CamCafe; FTransform CamDesde;
	TArray<TWeakObjectPtr<AActor>> Ocultados;
	TArray<TPair<TWeakObjectPtr<UPrimitiveComponent>, bool>> SombrasApagadas;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> CafeLiquido;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> CafeChorro;
	void CafeLlenado(float Nivel, bool bChorro);
	// comer
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Bocado;
	float TenYawResto = 0.f, TenPitchResto = 0.f, TenYawComida = 0.f;
	FQuat PoseTenedor(const FATMInteractivoDatos& D, float Yaw, float Pitch) const;
	FQuat RotMano(const FATMInteractivoDatos& D) const;
	bool RutaLibre(const TArray<FVector>& R) const;
	FVector EnRuta(const TArray<FVector>& R, float S, FVector* Tan = nullptr) const;
	bool AlguienAdelante(const FVector& P, const FVector& Dir) const;
	void PoseCafe(float Dt);
	void OcultarCuerpo(bool bSi, const FATMInteractivoDatos& D);
	void MoverVasito(const FVector& Centro, const FRotator& Rot);

	EEstado Estado = EEstado::Libre;
	TWeakObjectPtr<UATMInteractivo> Mirado;    // el que tiene el aviso
	TWeakObjectPtr<UATMInteractivo> Activo;    // el que se esta usando
	float TElegir = 0.f;
	bool bDisponibleAhora = false;
	FKey Simulada; bool bSimulada = false;

	// accion en curso
	float T = 0.f;                // tiempo en la fase
	int32 Fase = 0;
	bool bVolviendo = false;
	bool bRapido = false;
	FTransform Origen;            // lugar del objeto en el mundo
	FTransform OrigenRel;         // lugar relativo, si esta pegado a algo (papel sobre las rodillas)
	bool bOrigenPegado = false;
	FTransform Lugar() const;     // donde vuelve ahora (si esta pegado a un cuerpo que respira, lo sigue)
	FTransform Desde;             // desde donde viaja en esta fase (mundo)
	FRotator MiradaFija;          // la mirada queda quieta mientras se usa el objeto
	bool bMiradaFija = false;
	float PitchExtra = 0.f;       // la cabeza acompana el trago
	float FovObjetivo = 82.f;
	float TFueraDeVista = 0.f;
	int32 Pagina = 0;             // pagina abierta (Hojear)
	int32 Giro = 0;               // -1 / +1 mientras se da vuelta una hoja
	float TGiro = 0.f;
	float Apertura = 0.f;         // 0 cerrada .. 1 abierta (tapa)

	// piezas de la carpeta (se crean al abrirla)
	UPROPERTY() TObjectPtr<USceneComponent> BisagraTapa;
	UPROPERTY() TObjectPtr<USceneComponent> BisagraHoja;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> TapaFrente;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> TapaDorso;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> PaginaDer;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> PaginaIzq;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> HojaFrente;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> HojaDorso;
	void ArmarCarpeta(UATMInteractivo* C);
	void DesarmarCarpeta();
	void PonerPaginas();
	void TexturaEn(UStaticMeshComponent* M, UTexture2D* Tx);
	UStaticMeshComponent* Plano(AActor* Dueno, USceneComponent* Padre, const FName& Nombre);

	// aviso en pantalla
	TSharedPtr<SWidget> Aviso;
	TSharedPtr<STextBlock> AvisoTexto;
	TSharedPtr<STextBlock> AvisoTecla;
	TSharedPtr<STextBlock> AvisoTexto2;
	TSharedPtr<STextBlock> AvisoTecla2;
	TSharedPtr<SWidget> AvisoParte2;
	float AvisoOpacidad = 0.f;
	FString AvisoActual;
	FSlateFontInfo FMedia, FBold;
	void MostrarAviso(const FString& Tecla, const FString& Texto, const FString& Tecla2 = FString(), const FString& Texto2 = FString());
	void OcultarAviso();
	void QuitarAviso();
	bool bAvisoVisible = false;

	// utilidades
	UATMInteractivo* Elegir(const FTransform& Ojo) const;
	bool LineaDeVista(const FTransform& Ojo, UATMInteractivo* C, const FVector& P) const;
	FTransform Ojo() const;
	FTransform EnMano(const FVector& Pos, const FRotator& Rot, bool bVertical = false) const;
	void Mover(const FTransform& Tr);
	void Sonar(const TArray<TObjectPtr<USoundBase>>& L, float VolRel = 1.f);
	TMap<const void*, int32> UltimaVariante;   // v16: no repetir dos veces seguidas la misma variante
	void Terminar();
	void FijarMirada(bool bSi);
	bool KeyJust(const FKey& K) const;
};
