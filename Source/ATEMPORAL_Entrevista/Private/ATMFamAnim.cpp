#include "ATMFamAnim.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimationPoseData.h"
#include "BonePose.h"
#include "BoneContainer.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

void FATMFamAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	Dt = FMath::Clamp(DeltaSeconds, 0.001f, 0.1f);
	if (const UATMFamAnim* A = Cast<UATMFamAnim>(InAnimInstance))
	{
		Cara = A->Cara.Get();
		D = A->Datos;
		if (NombreMalla.IsEmpty())
			if (const USkeletalMeshComponent* M = InAnimInstance->GetSkelMeshComponent())
				if (M->GetSkeletalMeshAsset()) NombreMalla = M->GetSkeletalMeshAsset()->GetName();
	}
}

bool FATMFamAnimProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();                                   // pose sentada (es la pose de reposo de la malla)
	if (Cara)
	{
		FAnimationPoseData PoseData(Output);
		Cara->GetAnimationPose(PoseData, FAnimExtractContext(double(D.TCara), false));   // parpadeos y expresiones existentes
	}
	// v19: salto de tiempo de la toma -> fundido de 0.45 s desde la ultima pose que se vio (sin saltos de expresion)
	{
		const int32 NB = Output.Pose.GetNumBones();
		const bool bSalto = bHayPrev && PrevT >= 0.f && FMath::Abs(D.TCara - (PrevT + Dt)) > 0.12f;
		if (bSalto && PrevBase.Num() == NB) { Foto = PrevBase; TFundido = 0.f; }
		if (TFundido < 0.45f && Foto.Num() == NB)
		{
			TFundido += Dt;
			const float x = FMath::Clamp(TFundido / 0.45f, 0.f, 1.f), a = x * x * (3.f - 2.f * x);
			int32 k = 0;
			for (FCompactPoseBoneIndex I : Output.Pose.ForEachBoneIndex())
			{
				FTransform T; T.Blend(Foto[k], Output.Pose[I], a); Output.Pose[I] = T; ++k;
			}
		}
		PrevBase.SetNum(NB);
		int32 k = 0;
		for (FCompactPoseBoneIndex I : Output.Pose.ForEachBoneIndex()) PrevBase[k++] = Output.Pose[I];
		PrevT = D.TCara; bHayPrev = true;
	}
	// v19: parpadeo propio (desfasado entre personas y continuo aunque el guion salte)
	if (D.bParpadeoPropio)
	{
		Output.Curve.Set(TEXT("AK_09_EyeBlinkLeft"), D.Parpadeo);
		Output.Curve.Set(TEXT("AK_10_EyeBlinkRight"), D.Parpadeo);
	}
	const FBoneContainer& BC = Output.Pose.GetBoneContainer();
	if (!bIndicesListos || Serie != BC.GetSerialNumber() || IndicesNombres != D.Huesos)
	{
		Indices.Reset(); IndicesNombres = D.Huesos; Serie = BC.GetSerialNumber(); bIndicesListos = true;
		for (const FName& N : D.Huesos)
		{
			FBoneReference R(N);
			R.Initialize(BC);
			Indices.Add(R.IsValidToEvaluate(BC) ? R.GetCompactPoseIndex(BC) : FCompactPoseBoneIndex(INDEX_NONE));
		}
	}
	if (D.Deltas.Num() == Indices.Num() && Indices.Num() > 0)
	{
		FCSPose<FCompactPose> CS;
		CS.InitPose(Output.Pose);
		for (int32 i = 0; i < Indices.Num(); ++i)
		{
			const FCompactPoseBoneIndex Idx = Indices[i];
			if (Idx.GetInt() == INDEX_NONE) continue;
			const FQuat& Q = D.Deltas[i];
			if (Q.Equals(FQuat::Identity, 1.e-6f)) continue;
			FTransform T = CS.GetComponentSpaceTransform(Idx);
			T.SetRotation((Q * T.GetRotation()).GetNormalized());
			TArray<FBoneTransform, TInlineAllocator<1>> B;
			B.Add(FBoneTransform(Idx, T));
			CS.LocalBlendCSBoneTransforms(B, 1.f);
		}
		FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
	}
	static IConsoleVariable* CVPost = IConsoleManager::Get().RegisterConsoleVariable(TEXT("atm.PosturaFam"), 1, TEXT("ATEMPORAL: 1 = capa correctiva de postura en Familia (0 = apagada, para comparar)"));
	if (CVPost->GetInt() != 0) Postura(Output);
	return true;
}

// ======================================================================== v22: postura sentada (Familia)
// La pose sentada de cada familiar es la pose de reposo de su malla (pelvis bien apoyada: 9 cm sobre el asiento en todos,
// claviculas ya bajas). Lo que la hacia rigida: la columna casi recta (spine, spine1 y spine2 alineados) y la pelvis sin
// basculacion. Aca la pelvis bascula un poco atras y la flexion se reparte hacia arriba; la cabeza conserva hacia donde
// mira, los pies no se mueven y las manos quedan exactamente donde estaban (sobre la mesa, el plato o el regazo).
static void FIK2(FCSPose<FCompactPose>& CS, FCompactPoseBoneIndex CA, FCompactPoseBoneIndex CB, FCompactPoseBoneIndex CC, const FVector& Obj, const FVector& PoloDir)
{
	auto Pos = [&CS](FCompactPoseBoneIndex C) { return CS.GetComponentSpaceTransform(C).GetLocation(); };
	auto Rot = [&CS](FCompactPoseBoneIndex C, const FQuat& Q)
	{
		if (Q.Equals(FQuat::Identity, 1.e-6f)) return;
		FTransform T = CS.GetComponentSpaceTransform(C); T.SetRotation((Q * T.GetRotation()).GetNormalized());
		TArray<FBoneTransform, TInlineAllocator<1>> X; X.Add(FBoneTransform(C, T)); CS.LocalBlendCSBoneTransforms(X, 1.f);
	};
	const FVector A = Pos(CA), B = Pos(CB), C = Pos(CC);
	const float La = FVector::Dist(A, B), Lb = FVector::Dist(B, C);
	if (La < 1.f || Lb < 1.f) return;
	FVector Dir = Obj - A; float Dd = Dir.Size(); if (Dd < 1.f) return; Dir /= Dd;
	Dd = FMath::Clamp(Dd, FMath::Abs(La - Lb) + 0.5f, (La + Lb) * 0.9985f);
	FVector Polo = PoloDir - Dir * FVector::DotProduct(PoloDir, Dir);
	if (!Polo.Normalize()) return;
	const float CosA = FMath::Clamp((La * La + Dd * Dd - Lb * Lb) / (2.f * La * Dd), -1.f, 1.f);
	const FVector Bn = A + Dir * (La * CosA) + Polo * (La * FMath::Sqrt(FMath::Max(0.f, 1.f - CosA * CosA)));
	Rot(CA, FQuat::FindBetweenNormals((B - A).GetSafeNormal(), (Bn - A).GetSafeNormal()));
	const FVector B2 = Pos(CB), C2 = Pos(CC);
	Rot(CB, FQuat::FindBetweenNormals((C2 - B2).GetSafeNormal(), ((A + Dir * Dd) - B2).GetSafeNormal()));
}

void FATMFamAnimProxy::Postura(FPoseContext& Output)
{
	const FBoneContainer& BC = Output.Pose.GetBoneContainer();
	if (!bPost || SeriePost != BC.GetSerialNumber())
	{
		SeriePost = BC.GetSerialNumber(); IxP.Reset(); bPost = true;
		static const TCHAR* Nom[] = { TEXT("Bip01-Pelvis"), TEXT("Bip01-Spine"), TEXT("Bip01-Spine1"), TEXT("Bip01-Spine2"), TEXT("Bip01-Neck"), TEXT("Bip01-Head"),
			TEXT("Bip01-L-Thigh"), TEXT("Bip01-L-Calf"), TEXT("Bip01-L-Foot"), TEXT("Bip01-L-Clavicle"), TEXT("Bip01-L-UpperArm"), TEXT("Bip01-L-Forearm"), TEXT("Bip01-L-Hand"),
			TEXT("Bip01-R-Thigh"), TEXT("Bip01-R-Calf"), TEXT("Bip01-R-Foot"), TEXT("Bip01-R-Clavicle"), TEXT("Bip01-R-UpperArm"), TEXT("Bip01-R-Forearm"), TEXT("Bip01-R-Hand") };
		for (const TCHAR* N : Nom)
		{
			FBoneReference R{ FName(N) }; R.Initialize(BC);
			IxP.Add(R.IsValidToEvaluate(BC) ? R.GetCompactPoseIndex(BC) : FCompactPoseBoneIndex(INDEX_NONE));
		}
		for (const FCompactPoseBoneIndex& I : IxP) if (I.GetInt() == INDEX_NONE) { IxP.Reset(); break; }
		FRandomStream R(int32(GetTypeHash(NombreMalla)));
		PTilt = R.FRandRange(4.f, 7.f);
		PFlex[0] = R.FRandRange(1.f, 2.f); PFlex[1] = R.FRandRange(2.f, 3.5f); PFlex[2] = R.FRandRange(2.f, 3.5f);
		PCuello = R.FRandRange(0.5f, 2.f);
		const float As = R.FRandRange(-1.2f, 1.2f); PClav[0] = As; PClav[1] = -As;
		PLado = R.FRandRange(-1.3f, 1.3f);
	}
	if (IxP.Num() != 20) return;
	FCSPose<FCompactPose> CS; CS.InitPose(Output.Pose);
	auto TC = [&CS](FCompactPoseBoneIndex C) { return CS.GetComponentSpaceTransform(C); };
	auto Pos = [&CS](FCompactPoseBoneIndex C) { return CS.GetComponentSpaceTransform(C).GetLocation(); };
	auto Poner = [&CS](FCompactPoseBoneIndex C, const FTransform& T) { TArray<FBoneTransform, TInlineAllocator<1>> X; X.Add(FBoneTransform(C, T)); CS.LocalBlendCSBoneTransforms(X, 1.f); };
	auto Aplicar = [&](FCompactPoseBoneIndex C, const FQuat& Q) { if (Q.Equals(FQuat::Identity, 1.e-6f)) return; FTransform T = TC(C); T.SetRotation((Q * T.GetRotation()).GetNormalized()); Poner(C, T); };
	const FVector Up(0, 0, 1), Fr(0, 1, 0);
	const FVector Lat = FVector::CrossProduct(Fr, Up);
	auto Inclina = [&](float G) { return FQuat(Lat, FMath::DegreesToRadians(G)); };
	auto Ladea = [&](float G) { return FQuat(Fr, FMath::DegreesToRadians(G)); };
	const FCompactPoseBoneIndex CPel = IxP[0], CSp = IxP[1], CSp1 = IxP[2], CSp2 = IxP[3], CNeck = IxP[4], CHead = IxP[5];
	auto L = [&](int32 k, int32 j) { return IxP[6 + 7 * k + j]; };     // j: 0 muslo, 1 pantorrilla, 2 pie, 3 clavicula, 4 brazo, 5 antebrazo, 6 mano
	// lo que se conserva
	FTransform Pie0[2], Man0[2]; FVector Polo[2], PoloB[2];
	for (int32 k = 0; k < 2; ++k)
	{
		Pie0[k] = TC(L(k, 2)); Man0[k] = TC(L(k, 6));
		Polo[k] = Pos(L(k, 1)) - FMath::ClosestPointOnInfiniteLine(Pos(L(k, 0)), Pie0[k].GetLocation(), Pos(L(k, 1)));
		if (Polo[k].SizeSquared() < 0.25f) Polo[k] = Fr;
	}
	const FQuat Cabeza0 = TC(CHead).GetRotation();
	// verificar el frente: la cara mira hacia +Y del componente (si no, no se toca nada)
	// pelvis atras, flexion repartida hacia arriba, leve asimetria lateral
	{
		FTransform P = TC(CPel);
		P.SetRotation((Inclina(-PTilt) * Ladea(PLado) * P.GetRotation()).GetNormalized());
		Poner(CPel, P);
		Aplicar(CSp, Inclina(PFlex[0]));
		Aplicar(CSp1, Inclina(PFlex[1]) * Ladea(-0.55f * PLado));
		Aplicar(CSp2, Inclina(PFlex[2]) * Ladea(-0.45f * PLado));
		Aplicar(CNeck, Inclina(PCuello));
	}
	for (int32 k = 0; k < 2; ++k)
	{
		FIK2(CS, L(k, 0), L(k, 1), L(k, 2), Pie0[k].GetLocation(), Polo[k]);
		FTransform F = TC(L(k, 2)); F.SetRotation(Pie0[k].GetRotation()); Poner(L(k, 2), F);
	}
	// hombros: un lado apenas mas bajo que el otro (las claviculas ya descansan en la pose de la malla)
	{
		const FVector U = (Pos(CNeck) - Pos(CSp1)).GetSafeNormal();
		for (int32 k = 0; k < 2; ++k)
		{
			const FVector V = (Pos(L(k, 4)) - Pos(L(k, 3))).GetSafeNormal();
			FVector Ab = -U - V * FVector::DotProduct(-U, V);
			if (!Ab.Normalize()) continue;
			const float a = FMath::DegreesToRadians(PClav[k]);
			Aplicar(L(k, 3), FQuat::FindBetweenNormals(V, (V * FMath::Cos(a) + Ab * FMath::Sin(a)).GetSafeNormal()));
		}
	}
	// cabeza: conserva hacia donde miraba
	{
		FQuat Qc = Cabeza0 * TC(CHead).GetRotation().Inverse();
		Aplicar(CNeck, FQuat::Slerp(FQuat::Identity, Qc, 0.4f));
		Qc = Cabeza0 * TC(CHead).GetRotation().Inverse();
		Aplicar(CHead, FQuat::Slerp(FQuat::Identity, Qc, 0.9f));
	}
	// manos: exactamente donde estaban (mesa, plato, vaso, regazo), con el codo hacia donde ya apuntaba
	for (int32 k = 0; k < 2; ++k)
	{
		const FVector S = Pos(L(k, 4)), E = Pos(L(k, 5)), H = Pos(L(k, 6));
		PoloB[k] = E - FMath::ClosestPointOnInfiniteLine(S, H, E);
		if (PoloB[k].SizeSquared() < 0.25f) PoloB[k] = -Up;
		FIK2(CS, L(k, 4), L(k, 5), L(k, 6), Man0[k].GetLocation(), PoloB[k]);
		FTransform T = TC(L(k, 6)); T.SetRotation(Man0[k].GetRotation()); Poner(L(k, 6), T);
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
}
