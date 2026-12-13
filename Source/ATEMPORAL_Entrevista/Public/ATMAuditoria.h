// ATEMPORAL (v19) - auditoria de animacion (solo pruebas: atm.Prueba 3).
// Mide, cuadro a cuadro y sobre la pose final que se ve en pantalla:
//  - brazos / manos que atraviesan objetos (mesa, sillas, escritorio, platos, paredes)
//  - brazos / manos que se meten en el cuerpo propio o en el del vecino
//  - giros de cabeza demasiado rapidos, saltos de un cuadro y cuello pasado de angulo
//  - saltos de la mano en un cuadro
// Escribe un resumen por personaje y la lista de eventos en Saved/ATM_Auditoria/<nombre>.txt
#pragma once

#include "CoreMinimal.h"

class USkeletalMeshComponent;
class UWorld;
class AActor;

struct FATMAudPj
{
	TWeakObjectPtr<USkeletalMeshComponent> C;
	FString Nombre;
	bool bPrev = false;
	FQuat PrevCuello = FQuat::Identity;
	FVector PrevMano[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector PrevPelvis = FVector::ZeroVector;
	float MaxVel = 0.f, TMaxVel = 0.f, MaxCuello = 0.f, TMaxCuello = 0.f, SumaVel = 0.f;
	int32 Muestras = 0, NClip = 0, NVecino = 0, NPropio = 0, NSalto = 0, NBrusco = 0, NCuello = 0;
};

struct FATMAudEvento { float T = 0.f; FString Pj, Tipo, Detalle; };

class ATEMPORAL_ENTREVISTA_API FATMAuditoria
{
public:
	void Agregar(USkeletalMeshComponent* C, const FString& Nombre);
	void Tick(UWorld* W, float Ts, float Dt);
	void Guardar(const FString& Nombre) const;
	bool Vacia() const { return Pjs.Num() == 0; }

	TArray<FATMAudPj> Pjs;
	TArray<FATMAudEvento> Eventos;
	TArray<TWeakObjectPtr<AActor>> Ignorar;
	TArray<FString> Posturas;          // v22: medicion de postura cada 2.5 s por personaje
	float TUltPostura = -10.f;
	static FString MedirPostura(UWorld* W, USkeletalMeshComponent* C, const TArray<TWeakObjectPtr<AActor>>& Ign);
private:
	TMap<FString, float> UltimoAviso;
	float TUlt = -1.f;
	void Evento(float T, const FString& Pj, const FString& Tipo, const FString& Detalle, float Intervalo = 2.f);
};
