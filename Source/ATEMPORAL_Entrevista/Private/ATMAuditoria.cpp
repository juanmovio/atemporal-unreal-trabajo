#include "ATMAuditoria.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "CollisionQueryParams.h"
#include "Math/UnrealMathUtility.h"
#include "Engine/SkeletalMesh.h"
#include "AnimationRuntime.h"

DEFINE_LOG_CATEGORY_STATIC(LogATMAud, Log, All);

namespace
{
	struct FSeg { FVector A, B; float R; const TCHAR* Nombre; int32 Lado; };   // Lado: 0 izq, 1 der, -1 centro

	bool Hueso(USkeletalMeshComponent* C, const TCHAR* N, FVector& Out)
	{
		if (C->GetBoneIndex(FName(N)) == INDEX_NONE) return false;
		Out = C->GetSocketLocation(FName(N)); return true;
	}
	bool Segmentos(USkeletalMeshComponent* C, TArray<FSeg>& S)
	{
		S.Reset();
		FVector Sp1, Nk, Hd, Pl;
		if (!Hueso(C, TEXT("Bip01-Spine1"), Sp1) || !Hueso(C, TEXT("Bip01-Neck"), Nk) || !Hueso(C, TEXT("Bip01-Head"), Hd) || !Hueso(C, TEXT("Bip01-Pelvis"), Pl)) return false;
		S.Add({ Pl, Sp1, 13.f, TEXT("cadera"), -1 });
		S.Add({ Sp1, Nk, 13.f, TEXT("torso"), -1 });
		S.Add({ Hd, Hd + (Hd - Nk).GetSafeNormal() * 12.f, 9.f, TEXT("cabeza"), -1 });
		const TCHAR* L[2] = { TEXT("L"), TEXT("R") };
		for (int32 s = 0; s < 2; ++s)
		{
			FVector U, F, H, D;
			if (!Hueso(C, *FString::Printf(TEXT("Bip01-%s-UpperArm"), L[s]), U) || !Hueso(C, *FString::Printf(TEXT("Bip01-%s-Forearm"), L[s]), F) || !Hueso(C, *FString::Printf(TEXT("Bip01-%s-Hand"), L[s]), H)) continue;
			if (!Hueso(C, *FString::Printf(TEXT("Bip01-%s-Finger2"), L[s]), D)) D = H + (H - F).GetSafeNormal() * 8.f;
			const FVector Punta = D + (D - H).GetSafeNormal() * 6.f;
			S.Add({ U, F, 4.5f, TEXT("brazo"), s });
			S.Add({ F, H, 3.8f, TEXT("antebrazo"), s });
			S.Add({ H, Punta, 2.6f, TEXT("mano"), s });
		}
		// piernas (Lado 10 izq, 11 der): contra sillas, mesas y el propio cuerpo
		for (int32 s = 0; s < 2; ++s)
		{
			FVector Th, Ca, Ft, To;
			if (!Hueso(C, *FString::Printf(TEXT("Bip01-%s-Thigh"), L[s]), Th) || !Hueso(C, *FString::Printf(TEXT("Bip01-%s-Calf"), L[s]), Ca) || !Hueso(C, *FString::Printf(TEXT("Bip01-%s-Foot"), L[s]), Ft)) continue;
			if (!Hueso(C, *FString::Printf(TEXT("Bip01-%s-Toe0"), L[s]), To)) To = Ft + (Ft - Ca).GetSafeNormal() * 10.f;
			S.Add({ Th, Ca, 7.f, TEXT("muslo"), 10 + s });
			S.Add({ Ca, Ft, 5.f, TEXT("pantorrilla"), 10 + s });
			S.Add({ Ft, To, 4.f, TEXT("pie"), 10 + s });
		}
		return true;
	}
	float DistSeg(const FSeg& a, const FSeg& b)
	{
		FVector P, Q;
		FMath::SegmentDistToSegmentSafe(a.A, a.B, b.A, b.B, P, Q);
		return FVector::Dist(P, Q);
	}
	bool EsExtremidad(const FSeg& s) { return s.Lado >= 0; }
	bool EsBrazo(const FSeg& s) { return s.Lado == 0 || s.Lado == 1; }
	const TCHAR* LadoTxt(const FSeg& s) { return (s.Lado == 0 || s.Lado == 10) ? TEXT("izq") : (s.Lado == 1 || s.Lado == 11) ? TEXT("der") : TEXT(""); }
}

void FATMAuditoria::Agregar(USkeletalMeshComponent* C, const FString& Nombre)
{
	if (!C) return;
	FATMAudPj P; P.C = C; P.Nombre = Nombre; Pjs.Add(P);
	if (C->GetOwner()) Ignorar.Add(C->GetOwner());
}

void FATMAuditoria::Evento(float T, const FString& Pj, const FString& Tipo, const FString& Detalle, float Intervalo)
{
	const FString K = Pj + TEXT("|") + Tipo + TEXT("|") + Detalle;
	if (const float* U = UltimoAviso.Find(K)) if (T - *U < Intervalo) return;
	UltimoAviso.Add(K, T);
	Eventos.Add({ T, Pj, Tipo, Detalle });
}

void FATMAuditoria::Tick(UWorld* W, float Ts, float Dt)
{
	if (W && Ts - TUltPostura >= 2.5f)
	{
		TUltPostura = Ts;
		for (FATMAudPj& Pj : Pjs)
			if (USkeletalMeshComponent* C = Pj.C.Get())
				if (C->ShouldRender() && C->GetBoneIndex(TEXT("Bip01-L-Clavicle")) != INDEX_NONE)
					Posturas.Add(FString::Printf(TEXT("%7.2f  %-22s %s"), Ts, *Pj.Nombre, *MedirPostura(W, C, Ignorar)));
	}

	if (!W || Pjs.Num() == 0) return;
	if (TUlt >= 0.f && Ts - TUlt < 1.f / 40.f) return;
	const float Paso = TUlt < 0.f ? Dt : Ts - TUlt;
	TUlt = Ts;
	FCollisionQueryParams Q(TEXT("ATMAud"), true);
	for (const TWeakObjectPtr<AActor>& A : Ignorar) if (A.IsValid()) Q.AddIgnoredActor(A.Get());

	TArray<TArray<FSeg>> Todos; Todos.SetNum(Pjs.Num());
	for (int32 i = 0; i < Pjs.Num(); ++i)
	{
		USkeletalMeshComponent* C = Pjs[i].C.Get();
		if (!C || !C->ShouldRender() || (C->GetOwner() && C->GetOwner()->IsHidden())) continue;
		Segmentos(C, Todos[i]);
	}
	for (int32 i = 0; i < Pjs.Num(); ++i)
	{
		FATMAudPj& P = Pjs[i];
		USkeletalMeshComponent* C = P.C.Get();
		const TArray<FSeg>& S = Todos[i];
		if (!C || S.Num() == 0) { P.bPrev = false; continue; }

		// 1) brazos y manos contra objetos del escenario
		for (const FSeg& s : S)
		{
			// cuerpo y piernas: una esfera chica por el eje del hueso (si el eje entra en una silla o mesa, se ve)
			if (!EsBrazo(s))
			{
				TArray<FHitResult> Hs;
				const float Rr = FCString::Strcmp(s.Nombre, TEXT("cabeza")) == 0 ? 5.f : s.Lado < 0 ? 6.f : 2.5f;
				W->SweepMultiByChannel(Hs, s.A, s.B, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Rr), Q);
				for (const FHitResult& H : Hs)
					if (H.GetActor()) { Evento(Ts, P.Nombre, TEXT("atraviesa"), FString::Printf(TEXT("%s %s -> %s"), LadoTxt(s), s.Nombre, *H.GetActor()->GetActorNameOrLabel())); ++P.NClip; break; }
				continue;
			}
			FHitResult H;
			if (W->LineTraceSingleByChannel(H, s.A, s.B, ECC_Visibility, Q) && H.GetActor())
				Evento(Ts, P.Nombre, TEXT("atraviesa"), FString::Printf(TEXT("%s %s -> %s"), s.Lado == 0 ? TEXT("izq") : TEXT("der"), s.Nombre, *H.GetActor()->GetActorNameOrLabel())), ++P.NClip;
			// y al reves (por si arranca adentro)
			if (W->LineTraceSingleByChannel(H, s.B, s.A, ECC_Visibility, Q) && H.GetActor())
				Evento(Ts, P.Nombre, TEXT("atraviesa"), FString::Printf(TEXT("%s %s -> %s"), s.Lado == 0 ? TEXT("izq") : TEXT("der"), s.Nombre, *H.GetActor()->GetActorNameOrLabel())), ++P.NClip;
		}
		// 2) brazos dentro del cuerpo propio (antebrazo o mano dentro del torso)
		for (const FSeg& s : S)
		{
			if (!(s.Lado >= 0 && (FCString::Strcmp(s.Nombre, TEXT("antebrazo")) == 0 || FCString::Strcmp(s.Nombre, TEXT("mano")) == 0))) continue;
			for (const FSeg& t : S)
			{
				if (EsBrazo(t) || FCString::Strcmp(t.Nombre, TEXT("cabeza")) == 0 || FCString::Strcmp(t.Nombre, TEXT("pie")) == 0) continue;
				const float d = DistSeg(s, t);
				if (d < s.R + t.R - 4.f) { Evento(Ts, P.Nombre, TEXT("se_mete_en_su_cuerpo"), FString::Printf(TEXT("%s %s en %s (%.1f cm)"), s.Lado == 0 ? TEXT("izq") : TEXT("der"), s.Nombre, t.Nombre, s.R + t.R - d)); ++P.NPropio; }
			}
		}
		// 3) contra el vecino
		for (int32 j = 0; j < Pjs.Num(); ++j)
		{
			if (j == i || Todos[j].Num() == 0) continue;
			if (FVector::Dist(S[0].A, Todos[j][0].A) > 160.f) continue;
			for (const FSeg& s : S)
			{
				if (!EsExtremidad(s) && FCString::Strcmp(s.Nombre, TEXT("cabeza")) != 0) continue;
				for (const FSeg& t : Todos[j])
				{
					const float d = DistSeg(s, t);
					if (d < s.R + t.R - 1.5f) { Evento(Ts, P.Nombre, TEXT("toca_vecino"), FString::Printf(TEXT("%s %s con %s de %s (%.1f cm)"), LadoTxt(s), s.Nombre, t.Nombre, *Pjs[j].Nombre, s.R + t.R - d)); ++P.NVecino; }
				}
			}
		}
		// 4) cabeza respecto del pecho: velocidad, saltos y angulo
		const int32 iS2 = C->GetBoneIndex(TEXT("Bip01-Spine2")), iH = C->GetBoneIndex(TEXT("Bip01-Head"));
		if (iS2 != INDEX_NONE && iH != INDEX_NONE)
		{
			const FQuat QS = C->GetBoneQuaternion(TEXT("Bip01-Spine2"), EBoneSpaces::WorldSpace), QH = C->GetBoneQuaternion(TEXT("Bip01-Head"), EBoneSpaces::WorldSpace);
			const FQuat Rel = QS.Inverse() * QH;
			if (P.bPrev && Paso > 0.f)
			{
				const float Ang = FMath::RadiansToDegrees(P.PrevCuello.AngularDistance(Rel));
				const float Vel = Ang / Paso;
				P.SumaVel += Vel; ++P.Muestras;
				if (Vel > P.MaxVel) { P.MaxVel = Vel; P.TMaxVel = Ts; }
				if (Vel > 240.f) { Evento(Ts, P.Nombre, TEXT("giro_brusco"), FString::Printf(TEXT("%.0f grados/s"), Vel), 1.f); ++P.NBrusco; }
				if (Ang > 10.f) { Evento(Ts, P.Nombre, TEXT("salto_cabeza"), FString::Printf(TEXT("%.1f grados en un cuadro"), Ang), 0.5f); ++P.NSalto; }
			}
			P.PrevCuello = Rel;
			// angulo de cuello: cuanto se aparta la cabeza (respecto del pecho) de la pose de reposo de la malla
			if (USkeletalMesh* M = C->GetSkeletalMeshAsset())
			{
				const FReferenceSkeleton& RS = M->GetRefSkeleton();
				const FQuat RS2 = FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, iS2).GetRotation();
				const FQuat RH = FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, iH).GetRotation();
				const FQuat QC = C->GetComponentQuat();
				const FQuat RelRef = (QC * RS2).Inverse() * (QC * RH);
				const float Ang = FMath::RadiansToDegrees(RelRef.AngularDistance(Rel));
				if (Ang > P.MaxCuello) { P.MaxCuello = Ang; P.TMaxCuello = Ts; }
				if (Ang > 65.f) { Evento(Ts, P.Nombre, TEXT("cuello_forzado"), FString::Printf(TEXT("%.0f grados respecto del pecho"), Ang)); ++P.NCuello; }
			}
		}
		// 5) saltos de mano en un cuadro (con el cuerpo quieto)
		FVector Pel = C->GetComponentLocation(); Hueso(C, TEXT("Bip01-Pelvis"), Pel);
		const TCHAR* L[2] = { TEXT("L"), TEXT("R") };
		for (int32 s = 0; s < 2; ++s)
		{
			FVector H; if (!Hueso(C, *FString::Printf(TEXT("Bip01-%s-Hand"), L[s]), H)) continue;
			if (P.bPrev && FVector::Dist(P.PrevPelvis, Pel) < 2.f && FVector::Dist(P.PrevMano[s], H) > 9.f * FMath::Max(1.f, Paso * 40.f))
			{ Evento(Ts, P.Nombre, TEXT("salto_mano"), FString::Printf(TEXT("%s %.1f cm en un cuadro"), s == 0 ? TEXT("izq") : TEXT("der"), FVector::Dist(P.PrevMano[s], H)), 0.5f); ++P.NSalto; }
			P.PrevMano[s] = H;
		}
		P.PrevPelvis = Pel;
		P.bPrev = true;
	}
}

void FATMAuditoria::Guardar(const FString& Nombre) const
{
	FString Txt = TEXT("RESUMEN (por personaje)\n");
	for (const FATMAudPj& P : Pjs)
		Txt += FString::Printf(TEXT("%-22s vel_cabeza_max=%.0f (t=%.1f) media=%.1f  cuello_max=%.0f (t=%.1f)  clip_obj=%d propio=%d vecino=%d saltos=%d bruscos=%d cuello=%d\n"),
			*P.Nombre, P.MaxVel, P.TMaxVel, P.Muestras ? P.SumaVel / P.Muestras : 0.f, P.MaxCuello, P.TMaxCuello, P.NClip, P.NPropio, P.NVecino, P.NSalto, P.NBrusco, P.NCuello);
	Txt += TEXT("\nEVENTOS\n");
	for (const FATMAudEvento& E : Eventos) Txt += FString::Printf(TEXT("%7.2f  %-22s %-20s %s\n"), E.T, *E.Pj, *E.Tipo, *E.Detalle);
	Txt += TEXT("\nPOSTURA\n");
	for (const FString& L : Posturas) { Txt += L; Txt += TEXT("\n"); }
	const FString Ruta = FPaths::ProjectSavedDir() / TEXT("ATM_Auditoria") / (Nombre + TEXT(".txt"));
	FFileHelper::SaveStringToFile(Txt, *Ruta, FFileHelper::EEncodingOptions::ForceUTF8);
	UE_LOG(LogATMAud, Display, TEXT("ATM auditoria guardada: %s (%d eventos)"), *Ruta, Eventos.Num());
}

// ======================================================================== v22: postura
// Angulos y distancias anatomicas sobre la pose final (espacio de mundo), para diagnosticar rigidez:
//  hombro: elevacion de la clavicula (grados sobre el plano perpendicular al tronco) y altura del hombro respecto de la base del cuello
//  brazo: abduccion (separacion lateral) y flexion (hacia adelante) del brazo; codo: flexion
//  columna: inclinacion de cada tramo respecto del anterior (pelvis->spine->spine1->spine2->cuello->cabeza)
//  pelvis: inclinacion (respecto de la vertical) y altura sobre lo que tiene abajo (asiento)
//  pies: altura del tobillo y de la punta sobre el piso; rodillas: separacion relativa a la cadera
FString FATMAuditoria::MedirPostura(UWorld* W, USkeletalMeshComponent* C, const TArray<TWeakObjectPtr<AActor>>& Ign)
{
	auto P = [&](const TCHAR* N) { return C->GetSocketLocation(FName(N)); };
	const FVector Pel = P(TEXT("Bip01-Pelvis")), Sp = P(TEXT("Bip01-Spine")), Sp1 = P(TEXT("Bip01-Spine1")), Sp2 = P(TEXT("Bip01-Spine2"));
	const FVector Nk = P(TEXT("Bip01-Neck")), Hd = P(TEXT("Bip01-Head"));
	const FVector LT = P(TEXT("Bip01-L-Thigh")), RT = P(TEXT("Bip01-R-Thigh"));
	const FVector U = (Nk - Pel).GetSafeNormal();
	FVector Lat = (P(TEXT("Bip01-L-UpperArm")) - P(TEXT("Bip01-R-UpperArm"))); Lat -= U * FVector::DotProduct(Lat, U); Lat = Lat.GetSafeNormal();
	// frente horizontal del pecho y de la pelvis (el signo sale de hacia donde miran los ojos)
	const FVector Ojo = (P(TEXT("Bip01-LEye")) + P(TEXT("Bip01-REye"))) * 0.5f - Hd;
	FVector Fc = FVector::CrossProduct(FVector(0, 0, 1), FVector(Lat.X, Lat.Y, 0.f)).GetSafeNormal();
	if (FVector::DotProduct(Ojo, Fc) < 0.f) Fc = -Fc;
	FVector LatP = LT - RT; LatP.Z = 0.f; LatP = LatP.GetSafeNormal();
	FVector Fp = FVector::CrossProduct(FVector(0, 0, 1), LatP).GetSafeNormal();
	if (FVector::DotProduct(Fp, Fc) < 0.f) Fp = -Fp;
	const float Deg = 180.f / PI;
	auto Ang = [&](const FVector& A, const FVector& B) { return FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.f, 1.f)) * Deg; };
	// pitch (sagital) de un segmento: positivo = hacia adelante respecto de la vertical del mundo
	auto Pitch = [&](const FVector& A, const FVector& B) { const FVector d = (B - A).GetSafeNormal(); return FMath::Atan2(FVector::DotProduct(d, Fc), d.Z) * Deg; };
	auto PitchP = [&](const FVector& A, const FVector& B) { const FVector d = (B - A).GetSafeNormal(); return FMath::Atan2(FVector::DotProduct(d, Fp), d.Z) * Deg; };
	const float GiroTorso = FMath::Atan2(FVector::DotProduct(Fc, LatP), FVector::DotProduct(Fc, Fp)) * Deg;
	FString S = FString::Printf(TEXT("giroPechoVsPelvis=%.0f "), GiroTorso);
	S += FString::Printf(TEXT("tronco=%.0f pelvis->sp=%.0f sp->sp1=%.0f sp1->sp2=%.0f sp2->cuello=%.0f cuello->cabeza=%.0f"),
		Pitch(Pel, Nk), Pitch(Pel, Sp), Pitch(Sp, Sp1), Pitch(Sp1, Sp2), Pitch(Sp2, Nk), Pitch(Nk, Hd));
	const TCHAR* Ld[2] = { TEXT("L"), TEXT("R") };
	for (int32 k = 0; k < 2; ++k)
	{
		const FVector Cl = P(*FString::Printf(TEXT("Bip01-%s-Clavicle"), Ld[k])), Ua = P(*FString::Printf(TEXT("Bip01-%s-UpperArm"), Ld[k]));
		const FVector Fa = P(*FString::Printf(TEXT("Bip01-%s-Forearm"), Ld[k])), Hn = P(*FString::Printf(TEXT("Bip01-%s-Hand"), Ld[k]));
		const FVector Fi = P(*FString::Printf(TEXT("Bip01-%s-Finger2"), Ld[k]));
		const float sx = k == 0 ? 1.f : -1.f;
		const FVector Cv = (Ua - Cl).GetSafeNormal();
		const float Elev = FMath::Asin(FMath::Clamp(FVector::DotProduct(Cv, U), -1.f, 1.f)) * Deg;
		const float AltHombro = FVector::DotProduct(Ua - Nk, U);
		const FVector Av = (Fa - Ua).GetSafeNormal();
		const float Abd = FMath::Atan2(FVector::DotProduct(Av, Lat) * sx, -FVector::DotProduct(Av, U)) * Deg;
		const float Flex = FMath::Atan2(FVector::DotProduct(Av, Fc), -FVector::DotProduct(Av, U)) * Deg;
		const float Codo = Ang(Fa - Ua, Hn - Fa);
		const float Muneca = Ang(Hn - Fa, Fi - Hn);
		S += FString::Printf(TEXT(" | %s clav=%.0f hombro=%.1fcm abd=%.0f flex=%.0f codo=%.0f muneca=%.0f manoX=%.0f"),
			Ld[k], Elev, AltHombro, Abd, Flex, Codo, Muneca, FVector::DotProduct(Hn - Pel, Lat) * sx);
	}
	// pelvis: altura sobre el asiento
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ATMPostura), true);
	if (AActor* O = C->GetOwner()) Q.AddIgnoredActor(O);
	for (const TWeakObjectPtr<AActor>& A : Ign) if (A.IsValid()) Q.AddIgnoredActor(A.Get());
	FHitResult H;
	float Asiento = -1.f; FString Sobre;
	if (W->LineTraceSingleByChannel(H, Pel + FVector(0, 0, 5), Pel - FVector(0, 0, 120), ECC_Visibility, Q))
	{ Asiento = Pel.Z - H.ImpactPoint.Z; Sobre = H.GetActor() ? H.GetActor()->GetActorNameOrLabel() : TEXT("?"); }
	S += FString::Printf(TEXT(" | pelvisSobre=%.1fcm(%s) pelvisTilt=%.0f"), Asiento, *Sobre, PitchP(Pel, Sp));
	for (int32 k = 0; k < 2; ++k)
	{
		const FVector Ft = P(*FString::Printf(TEXT("Bip01-%s-Foot"), Ld[k])), Tt = P(*FString::Printf(TEXT("Bip01-%s-Toe0"), Ld[k]));
		const FVector Kn = P(*FString::Printf(TEXT("Bip01-%s-Calf"), Ld[k]));
		float Piso = -1.f, PisoT = -1.f;
		if (W->LineTraceSingleByChannel(H, Ft + FVector(0, 0, 5), Ft - FVector(0, 0, 60), ECC_Visibility, Q)) Piso = Ft.Z - H.ImpactPoint.Z;
		if (W->LineTraceSingleByChannel(H, Tt + FVector(0, 0, 5), Tt - FVector(0, 0, 60), ECC_Visibility, Q)) PisoT = Tt.Z - H.ImpactPoint.Z;
		const float Rumbo = FMath::Atan2(FVector::DotProduct((Tt - Ft).GetSafeNormal2D(), LatP) * (k == 0 ? 1.f : -1.f), FVector::DotProduct((Tt - Ft).GetSafeNormal2D(), Fp)) * Deg;
		S += FString::Printf(TEXT(" | %s tobillo=%.1f punta=%.1f pieAbre=%.0f rodilla=%.0f"), Ld[k], Piso, PisoT, Rumbo,
			Ang(Kn - P(*FString::Printf(TEXT("Bip01-%s-Thigh"), Ld[k])), Ft - Kn));
	}
	const float Rod = FVector::Dist(P(TEXT("Bip01-L-Calf")), P(TEXT("Bip01-R-Calf"))), Cad = FVector::Dist(LT, RT);
	S += FString::Printf(TEXT(" | rodillas/cadera=%.2f"), Rod / FMath::Max(1.f, Cad));
	return S;
}
