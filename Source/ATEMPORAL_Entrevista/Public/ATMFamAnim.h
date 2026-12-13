// ATEMPORAL - Familia: instancia de animacion nativa para los familiares.
// Mantiene la toma facial existente (parpadeos y expresiones, muestreada al tiempo del guion) y le suma
// rotaciones calculadas por el director (respiracion, mirada, asentimientos, gestos, mandibula).
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "ATMFamAnim.generated.h"

class UAnimSequenceBase;

struct FATMFamDatos
{
	float TCara = 0.f;              // tiempo de la toma facial existente
	float Parpadeo = 0.f;           // v19: parpadeo propio de cada uno (0 abierto .. 1 cerrado), reemplaza al de la toma
	bool bParpadeoPropio = false;
	TArray<FName> Huesos;           // orden padre -> hijo
	TArray<FQuat> Deltas;           // rotacion extra en espacio de componente (pivote en el hueso)
};

USTRUCT()
struct ATEMPORAL_ENTREVISTA_API FATMFamAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FATMFamAnimProxy() {}
	FATMFamAnimProxy(UAnimInstance* InInstance) : FAnimInstanceProxy(InInstance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	UAnimSequenceBase* Cara = nullptr;
	FATMFamDatos D;
	TArray<FCompactPoseBoneIndex> Indices;
	TArray<FName> IndicesNombres;
	uint16 Serie = 0;
	bool bIndicesListos = false;
	// v19: cuando el tiempo de la toma salta (el guion se adelanta o repite una espera) la cara no salta: se funde
	float Dt = 1.f / 60.f, PrevT = -1.f, TFundido = 10.f;
	TArray<FTransform> PrevBase, Foto;
	FBlendedCurve PrevCurva, FotoCurva;
	bool bHayPrev = false;
	// v22: capa correctiva de postura sentada (pelvis, columna, claviculas) con pies y manos en su lugar (IK)
	void Postura(FPoseContext& Output);
	bool bPost = false; uint16 SeriePost = 0;
	TArray<FCompactPoseBoneIndex> IxP;            // pelvis, spine, spine1, spine2, cuello, cabeza, (muslo, pantorrilla, pie, clavicula, brazo, antebrazo, mano) x2
	float PTilt = 6.f, PFlex[3] = { 1.5f, 3.f, 3.f }, PCuello = 1.5f, PClav[2] = { 0.f, 0.f }, PLado = 0.f;
	FString NombreMalla;
};

UCLASS(Transient, NotBlueprintable)
class ATEMPORAL_ENTREVISTA_API UATMFamAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> Cara;
	FATMFamDatos Datos;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FATMFamAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete static_cast<FATMFamAnimProxy*>(InProxy); }
};
