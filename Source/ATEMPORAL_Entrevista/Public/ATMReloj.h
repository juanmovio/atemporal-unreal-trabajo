// ATEMPORAL - Etapa Trabajo (v16): reloj de pared de oficina que funciona de verdad.
// - Marca la hora real de la computadora (FDateTime::Now): horario y minutero coherentes.
// - Segundero de cuarzo: un pasito por segundo con un asentado muy corto (como un reloj real de pared).
// - Sigue andando todo el tiempo que la experiencia este abierta (no es una animacion grabada).
// - Interactivo con el sistema de siempre (UATMInteractivo, accion Observar): "[E] MIRAR RELOJ" acerca la vista
//   con un cambio suave de FOV y una leve orientacion de la camara; E o Esc vuelve al FOV original.
// - Tic muy suave y espacial (se oye apenas desde la silla, un poco mas al mirarlo de cerca). Sin brillos ni UI.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ATMInteraccion.h"
#include "ATMReloj.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class USceneComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class USoundBase;
class USoundAttenuation;

// el punto a mirar es el centro de la esfera (no el de la caja)
UCLASS()
class ATEMPORAL_ENTREVISTA_API UATMInteractivoReloj : public UATMInteractivo
{
	GENERATED_BODY()
public:
	virtual FVector PuntoObjetivo() const override;
};

UCLASS()
class ATEMPORAL_ENTREVISTA_API AATMReloj : public AActor
{
	GENERATED_BODY()

public:
	AATMReloj();
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;
	FVector CentroEsfera() const;

	// medidas reales (cm): reloj de oficina de 32 cm
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") float Diametro = 32.f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") float Profundidad = 4.2f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") bool bHoraReal = true;            // si no, arranca en HoraInicial y avanza igual
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") FTimespan HoraInicial = FTimespan(10, 8, 0);
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") FLinearColor ColorCaja = FLinearColor(0.035f, 0.035f, 0.038f);
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") FLinearColor ColorEsfera = FLinearColor(0.80f, 0.79f, 0.76f);
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") FLinearColor ColorAgujas = FLinearColor(0.02f, 0.02f, 0.022f);
	// sonido
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") TArray<TObjectPtr<USoundBase>> Tic;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") float VolumenTic = 0.22f;
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") float VolumenTicCerca = 0.45f;    // mientras se lo mira de cerca
	UPROPERTY(EditAnywhere, Category = "ATEMPORAL|Reloj") float RadioSonido = 650.f;

	UPROPERTY(VisibleAnywhere, Category = "ATEMPORAL") TObjectPtr<UStaticMeshComponent> Caja;
	UPROPERTY(VisibleAnywhere, Category = "ATEMPORAL") TObjectPtr<UATMInteractivoReloj> Interactivo;
	UPROPERTY(VisibleAnywhere, Category = "ATEMPORAL") TObjectPtr<USceneComponent> Raiz;

protected:
	virtual void BeginPlay() override;

private:
	void Pintar();
	static constexpr int32 SegmentosAro = 48;
	void PonerHora(double SegundosDelDia, float FraccionPaso);
	UMaterialInstanceDynamic* Mat(const FLinearColor& C, float Rugosidad);
	UStaticMeshComponent* Pieza(const FName& Nombre, UStaticMesh* Malla, USceneComponent* Padre, int32 Grupo);
	UPROPERTY() TArray<int32> GrupoPieza;   // 0 caja, 1 esfera, 2 marcas/agujas

	UPROPERTY() TObjectPtr<UStaticMesh> MallaCilindro;
	UPROPERTY() TObjectPtr<UStaticMesh> MallaCubo;
	UPROPERTY() TObjectPtr<UMaterialInterface> MatBase;
	UPROPERTY() TObjectPtr<USoundAttenuation> Atenuacion;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Mats;
	UPROPERTY() TObjectPtr<USceneComponent> PivoteHora;
	UPROPERTY() TObjectPtr<USceneComponent> PivoteMinuto;
	UPROPERTY() TObjectPtr<USceneComponent> PivoteSegundo;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Piezas;
	UPROPERTY() TArray<TObjectPtr<UTextRenderComponent>> Numeros;

	double Base = 0.0;            // segundos del dia al empezar
	double TReal0 = 0.0;          // reloj de la maquina al empezar
	int64 UltimoSegundo = -1;
	int32 TicAlterno = 0;
};
