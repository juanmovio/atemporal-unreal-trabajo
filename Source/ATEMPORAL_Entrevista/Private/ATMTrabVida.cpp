#include "ATMTrabVida.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "AnimationRuntime.h"
#include "Animation/AnimNodeBase.h"
#include "BonePose.h"
#include "BoneContainer.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "MovieSceneSequencePlayer.h"

static const FVector TUp(0.f, 0.f, 1.f);
static float TSuave(float t) { t = FMath::Clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
static FQuat TEntre(const FVector& A, const FVector& B) { return FQuat::FindBetweenNormals(A.GetSafeNormal(), B.GetSafeNormal()); }

// ======================================================================== trayectoria de la secuencia (hilo de juego)
FTransform UATMTrabAnim::RaizEn(float T) const
{
	const UMovieScene3DTransformSection* S = Pista.Get();
	if (!S) return FTransform::Identity;
	auto Ch = S->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
	if (Ch.Num() < 9) return FTransform::Identity;
	const FFrameTime FT = ResTick.AsFrameTime(FMath::Max(0.0, double(T)));
	double V[9] = { 0, 0, 0, 0, 0, 0, 1, 1, 1 };
	for (int32 i = 0; i < 9; ++i) if (Ch[i]) Ch[i]->Evaluate(FT, V[i]);
	return FTransform(FRotator(V[4], V[5], V[3]), FVector(V[0], V[1], V[2]), FVector(V[6], V[7], V[8]));
}

float UATMTrabAnim::TiempoActual() const
{
	const UMovieSceneSequencePlayer* P = Reproductor.Get();
	return P ? float(P->GetCurrentTime().AsSeconds()) : 0.f;
}

void UATMTrabAnim::PrepararTramos(const TArray<FVector2D>& Caminatas, const TArray<FVector2D>& Giros)
{
	Tramos.Reset();
	for (const FVector2D& W : Caminatas)
	{
		if (W.Y - W.X < 0.1f) continue;
		if (Tramos.Num() && W.X - Tramos.Last().B < 0.05f) { Tramos.Last().B = FMath::Max(Tramos.Last().B, float(W.Y)); continue; }   // caminatas seguidas = una sola
		FATMTramo T; T.A = W.X; T.B = W.Y; Tramos.Add(T);
	}
	for (FATMTramo& T : Tramos)
	{
		const float D = T.B - T.A;
		T.TA = FMath::Min(Arranque, 0.42f * D);
		T.TD = FMath::Min(Frenado, 0.48f * D);
		// si aparece ya caminando (corte con los ojos cerrados) no arranca desde parado
		if (FVector::Dist(RaizEn(T.A).GetLocation(), RaizEn(T.A - 1.f / 30.f).GetLocation()) > 30.f) T.TA = 0.f;
		for (const FVector2D& G : Giros)
			if (FMath::Abs(G.X - T.B) < 0.06f && G.Y > G.X + 0.1f) { T.G1 = G.Y; T.QFin = RaizEn(G.Y).GetRotation(); break; }
	}
	bRuta = Tramos.Num() > 0 && Pista.IsValid();
}

// avance con aceleracion y frenado suaves: mismos instantes de inicio y fin, misma trayectoria
static float TRampa(float u) { u = FMath::Clamp(u, 0.f, 1.f); return u * u * u - 0.5f * u * u * u * u; }     // integral de la curva suave
static float TAvance(const FATMTramo& T, float t)
{
	const float D = T.B - T.A, x = FMath::Clamp(t - T.A, 0.f, D);
	const float K = D / FMath::Max(0.05f, D - 0.5f * T.TA - 0.5f * T.TD);
	float I;
	if (T.TA > 0.f && x < T.TA) I = T.TA * TRampa(x / T.TA);
	else if (T.TD > 0.f && x > D - T.TD) I = 0.5f * T.TA + (D - T.TD - T.TA) + T.TD * (0.5f - TRampa((D - x) / T.TD));
	else I = 0.5f * T.TA + (x - T.TA);
	return T.A + K * I;
}

FTransform UATMTrabAnim::RaizVisible(float T) const
{
	for (const FATMTramo& W : Tramos)
	{
		if (T >= W.A && T <= W.B)
		{
			FTransform R = RaizEn(TAvance(W, T));
			if (W.G1 > 0.f && T > W.B - 0.5f)          // el giro final empieza caminando (cabeza/torso por la mirada, despues el cuerpo)
				R.SetRotation(FQuat::Slerp(R.GetRotation(), W.QFin, 0.35f * TSuave((T - (W.B - 0.5f)) / 0.5f)).GetNormalized());
			return R;
		}
		if (W.G1 > 0.f && T > W.B && T < W.G1)
		{
			FTransform R = RaizEn(T);
			R.SetRotation(FQuat::Slerp(R.GetRotation(), W.QFin, 0.35f * (1.f - TSuave((T - W.B) / (W.G1 - W.B)))).GetNormalized());
			return R;
		}
	}
	return RaizEn(T);
}

void FATMTrabProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	Dt = FMath::Clamp(DeltaSeconds, 0.001f, 0.1f);
	UATMTrabAnim* A = Cast<UATMTrabAnim>(InAnimInstance);
	USkeletalMeshComponent* Src = A ? A->Fuente.Get() : nullptr;
	USkeletalMeshComponent* Mia = InAnimInstance->GetSkelMeshComponent();
	if (!A || !Src || !Mia || !Mia->GetSkeletalMeshAsset()) { bListo = false; return; }
	D = A->Datos;
	// la copia visible recorre la trayectoria de la secuencia con arranque y frenado graduales
	D.bFut = false;
	if (A->bRuta)
	{
		const float T = A->TiempoActual();
		FTransform R = A->RaizVisible(T);
		R.SetScale3D(Src->GetComponentScale());
		if (!Mia->IsUsingAbsoluteLocation()) { Mia->SetUsingAbsoluteLocation(true); Mia->SetUsingAbsoluteRotation(true); Mia->SetUsingAbsoluteScale(true); }
		Mia->SetWorldTransform(R);
		for (int32 k = 0; k < FATMTrabDatos::NFut; ++k) D.Fut[k] = A->RaizVisible(T + 0.1f * (k + 1));
		D.bFut = true;
	}
	D.Mundo = Mia->GetComponentTransform();
	if (!bListo)
	{
		const FReferenceSkeleton& RS = Mia->GetSkeletalMeshAsset()->GetRefSkeleton();
		const int32 N = RS.GetNum();
		Padre.SetNum(N); Ref.SetNum(N);
		for (int32 i = 0; i < N; ++i) { Padre[i] = RS.GetParentIndex(i); Ref[i] = RS.GetRefBonePose()[i]; }
		auto B = [&RS](const TCHAR* Nom) { return RS.FindBoneIndex(FName(Nom)); };
		IRaiz = 0; IPelvis = B(TEXT("Bip01-Pelvis")); ISpine = B(TEXT("Bip01-Spine")); ISpine1 = B(TEXT("Bip01-Spine1")); ISpine2 = B(TEXT("Bip01-Spine2"));
		INeck = B(TEXT("Bip01-Neck")); IHead = B(TEXT("Bip01-Head"));
		IOjo[0] = B(TEXT("Bip01-LEye")); IOjo[1] = B(TEXT("Bip01-REye"));
		IParpSup[0] = B(TEXT("Bip01-LEyeBlinkTop")); IParpSup[1] = B(TEXT("Bip01-REyeBlinkTop"));
		IParpInf[0] = B(TEXT("Bip01-LEyeBlinkBottom")); IParpInf[1] = B(TEXT("Bip01-REyeBlinkBottom"));
		IJaw = B(TEXT("Bip01-MJaw")); ILabio = B(TEXT("Bip01-MBottomLip"));
		Activos.Reset(); Calmables.Reset();
		for (const TCHAR* Nom : { TEXT("Bip01-Pelvis"), TEXT("Bip01-Spine1"), TEXT("Bip01-Spine2"), TEXT("Bip01-Head"), TEXT("Bip01-L-UpperArm"), TEXT("Bip01-R-UpperArm"),
			TEXT("Bip01-L-Forearm"), TEXT("Bip01-R-Forearm"), TEXT("Bip01-L-Thigh"), TEXT("Bip01-R-Thigh"), TEXT("Bip01-L-Calf"), TEXT("Bip01-R-Calf") })
			if (B(Nom) != INDEX_NONE) Activos.Add(B(Nom));
		for (const TCHAR* Nom : { TEXT("Bip01-Spine"), TEXT("Bip01-Spine1"), TEXT("Bip01-Spine2"), TEXT("Bip01-Neck"), TEXT("Bip01-Head"), TEXT("Bip01-L-Clavicle"), TEXT("Bip01-R-Clavicle"),
			TEXT("Bip01-L-UpperArm"), TEXT("Bip01-R-UpperArm"), TEXT("Bip01-L-Forearm"), TEXT("Bip01-R-Forearm"), TEXT("Bip01-L-Hand"), TEXT("Bip01-R-Hand") })
			if (B(Nom) != INDEX_NONE) Calmables.Add(B(Nom));
		// frente del cuerpo y de la cara en la pose de referencia (ojos respecto de la cabeza)
		if (IHead != INDEX_NONE && IOjo[0] != INDEX_NONE && IOjo[1] != INDEX_NONE)
		{
			const FVector H = FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, IHead).GetLocation();
			const FVector E = (FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, IOjo[0]).GetLocation() + FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, IOjo[1]).GetLocation()) * 0.5f;
			FVector F = E - H; PitchCaraRef = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(F.GetSafeNormal().Z, -1.f, 1.f)));
			F.Z = 0.f; if (F.Normalize()) { Frente = F; Lado = FVector::CrossProduct(Frente, TUp).GetSafeNormal(); }
		}
		bListo = IPelvis != INDEX_NONE && IHead != INDEX_NONE;
		bTieneHistoria = false;
		// v22: caracter postural de cada uno (estable: sale del nombre de la malla), sin simetria perfecta
		{
			FRandomStream R(int32(GetTypeHash(Mia->GetSkeletalMeshAsset()->GetName())));
			PTilt = R.FRandRange(7.f, 11.f);
			PFlex[0] = R.FRandRange(1.5f, 3.f); PFlex[1] = R.FRandRange(3.f, 5.f); PFlex[2] = R.FRandRange(3.f, 5.f);
			PCuello = R.FRandRange(1.f, 3.f);
			const float Cl = R.FRandRange(3.5f, 5.5f), As = R.FRandRange(-1.3f, 1.3f);
			PClav[0] = Cl + As; PClav[1] = Cl - As;
			const float Pr = R.FRandRange(2.f, 4.f);
			PProt[0] = Pr + R.FRandRange(-0.8f, 0.8f); PProt[1] = Pr + R.FRandRange(-0.8f, 0.8f);
			PCodo = R.FRandRange(7.f, 12.f); PCodoAsim = R.FRandRange(0.75f, 1.25f);
			// rodillas sentado: los hombres no las tienen juntas (se abren apenas, los pies no se mueven)
			const FString Nm = Mia->GetSkeletalMeshAsset()->GetName();
			PRodilla = Nm.Contains(TEXT("_M")) ? R.FRandRange(0.12f, 0.24f) : R.FRandRange(0.f, 0.05f);
			PLadoSent = R.FRandRange(-1.6f, 1.6f);
			PFase = R.FRandRange(0.f, 2.f * PI); PPeriodo = R.FRandRange(9.f, 14.f);
			bParams = true;
		}
		// ---- andar: piernas y brazos (medidas de la pose de referencia)
		const TCHAR* Ld[2] = { TEXT("L"), TEXT("R") };
		bPiernas = true;
		for (int32 k = 0; k < 2; ++k)
		{
			IMuslo[k] = B(*FString::Printf(TEXT("Bip01-%s-Thigh"), Ld[k])); IPant[k] = B(*FString::Printf(TEXT("Bip01-%s-Calf"), Ld[k]));
			IPie[k] = B(*FString::Printf(TEXT("Bip01-%s-Foot"), Ld[k])); IDedo[k] = B(*FString::Printf(TEXT("Bip01-%s-Toe0"), Ld[k]));
			IClav[k] = B(*FString::Printf(TEXT("Bip01-%s-Clavicle"), Ld[k])); IBrazo[k] = B(*FString::Printf(TEXT("Bip01-%s-UpperArm"), Ld[k]));
			IAntebrazo[k] = B(*FString::Printf(TEXT("Bip01-%s-Forearm"), Ld[k])); IMano[k] = B(*FString::Printf(TEXT("Bip01-%s-Hand"), Ld[k]));
			IDedoMano[k] = B(*FString::Printf(TEXT("Bip01-%s-Finger2"), Ld[k]));
			if (IDedoMano[k] == INDEX_NONE) IDedoMano[k] = B(*FString::Printf(TEXT("Bip01-%s-Finger1"), Ld[k]));
			for (int32 I : { IMuslo[k], IPant[k], IPie[k], IDedo[k], IClav[k], IBrazo[k], IAntebrazo[k], IMano[k] }) if (I == INDEX_NONE) bPiernas = false;
		}
		if (bPiernas && ISpine1 != INDEX_NONE && ISpine2 != INDEX_NONE && INeck != INDEX_NONE)
		{
			auto RC = [&RS](int32 I) { return FAnimationRuntime::GetComponentSpaceTransformRefPose(RS, I); };
			const FVector PL = RC(IPie[0]).GetLocation(), PR = RC(IPie[1]).GetLocation();
			Izq = FVector::DotProduct(PL - PR, Lado) >= 0.f ? Lado : -Lado;
			MedioAncho = FMath::Clamp(FMath::Abs(FVector::DotProduct(PL - PR, Izq)) * 0.5f, 5.f, 18.f);
			PelvisRefZ = RC(IPelvis).GetLocation().Z;
			RefPelvis = RC(IPelvis);
			RefMusloZ = 0.5f * (RC(IMuslo[0]).GetLocation().Z + RC(IMuslo[1]).GetLocation().Z);
			AltTobillo = 0.5f * (PL.Z + PR.Z); if (AltTobillo < 3.f || AltTobillo > 20.f) AltTobillo = 8.5f;
			const FVector T0 = RC(IDedo[0]).GetLocation();
			AdelPunta = FMath::Clamp(FVector::DotProduct(T0 - PL, Frente), 8.f, 20.f);
			AltPunta = FMath::Clamp(T0.Z, 0.5f, 6.f);
			AtrasTalon = 0.32f * AdelPunta;
			for (int32 k = 0; k < 2; ++k)
			{
				const FTransform M = RC(IMuslo[k]), Pn = RC(IPant[k]), Pi = RC(IPie[k]), De = RC(IDedo[k]);
				L1[k] = FMath::Max(10.f, FVector::Dist(M.GetLocation(), Pn.GetLocation()));
				L2[k] = FMath::Max(10.f, FVector::Dist(Pn.GetLocation(), Pi.GetLocation()));
				EjeMuslo[k] = M.GetRotation().UnrotateVector((Pn.GetLocation() - M.GetLocation()).GetSafeNormal());
				EjePant[k] = Pn.GetRotation().UnrotateVector((Pi.GetLocation() - Pn.GetLocation()).GetSafeNormal());
				EjePie[k] = Pi.GetRotation().UnrotateVector((De.GetLocation() - Pi.GetLocation()).GetSafeNormal());
				LadoPie[k] = Pi.GetRotation().UnrotateVector(Izq);
				BisagraMuslo[k] = M.GetRotation().UnrotateVector(-Lado);     // la rodilla dobla hacia adelante
				BisagraPant[k] = Pn.GetRotation().UnrotateVector(-Lado);
			}
			bBisagra = false; bFoto = false; bAndarIni = false; WAndar = 0.f;
		}
		else bPiernas = false;
	}
	// la malla de la secuencia ya evaluo este cuadro: se copia su pose local
	Src->HandleExistingParallelEvaluationTask(true, true);
	const TArray<FTransform>& L = Src->GetBoneSpaceTransforms();
	if (L.Num() == Ref.Num()) Fuente = L; else bListo = false;
}

// espacio de componente de un hueso a partir de poses locales (cadena corta de padres)
static FTransform TCS(const TArray<FTransform>& L, const TArray<int32>& P, int32 i)
{
	FTransform T = FTransform::Identity;
	while (i != INDEX_NONE) { T = T * L[i]; i = P[i]; }
	return T;
}

static FTransform TMezcla(const FTransform& A, const FTransform& B, float a)
{
	FTransform R;
	R.SetRotation(FQuat::Slerp(A.GetRotation(), B.GetRotation(), a).GetNormalized());
	R.SetTranslation(FMath::Lerp(A.GetTranslation(), B.GetTranslation(), a));
	R.SetScale3D(FMath::Lerp(A.GetScale3D(), B.GetScale3D(), a));
	return R;
}

bool FATMTrabProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();
	if (!bListo || Fuente.Num() != Ref.Num()) return true;
	const int32 N = Fuente.Num();
	const TArray<FTransform>& S = Fuente;

	// ---------- 1) cambios de animacion: deteccion de saltos de pose (en el mundo, para no confundir cambios de origen)
	const FVector PelvisMundo = D.Mundo.TransformPosition(TCS(S, Padre, IPelvis).GetLocation());
	bool bSalto = false, bTeleport = false;
	float MaxAng = 0.f;
	if (bTieneHistoria)
	{
		for (int32 i : Activos) MaxAng = FMath::Max(MaxAng, FMath::RadiansToDegrees(S[i].GetRotation().AngularDistance(PrevFuente[i].GetRotation())));
		const float dP = FVector::Dist(PelvisMundo, PrevPelvisMundo);
		if (dP > 60.f) bTeleport = true;
		else if ((MaxAng > 12.f && MaxAng > 3.5f * FMath::Max(AngPromedio, 1.f)) || dP > 7.f) bSalto = true;
		// actividad de la animacion (grados por segundo): un idle se aquieta, una accion no
		Actividad = FMath::Lerp(Actividad, MaxAng / Dt, 1.f - FMath::Exp(-Dt / 0.15f));
		if (!bSalto) AngPromedio = FMath::Lerp(AngPromedio, MaxAng, 1.f - FMath::Exp(-Dt / 0.3f));
	}
	if (!bTieneHistoria || bTeleport)
	{
		PrevFuente = S; PrevSalida = S; Filtrada = S; Foto = S; PrevMundo = D.Mundo; TFundido = 10.f; CalmaS = 0.f; Actividad = 0.f; AngPromedio = 2.f;
		bTieneHistoria = true; bSalto = false;
	}

	// ---------- 2) idle mas quieto: se filtra el movimiento lento de la animacion (sin tocar las acciones)
	TArray<FTransform> Cur = S;
	const float CalmaObj = D.Calma * (1.f - TSuave((Actividad - 12.f) / 23.f));
	CalmaS = FMath::FInterpTo(CalmaS, CalmaObj, Dt, CalmaObj < CalmaS ? 8.f : 1.5f);
	const float kf = 1.f - FMath::Exp(-Dt / 1.4f);
	for (int32 i : Calmables)
	{
		if (CalmaS < 0.01f) Filtrada[i] = S[i];
		else Filtrada[i].SetRotation(FQuat::Slerp(Filtrada[i].GetRotation(), S[i].GetRotation(), kf).GetNormalized());
		if (CalmaS > 0.f) Cur[i].SetRotation(FQuat::Slerp(S[i].GetRotation(), Filtrada[i].GetRotation(), CalmaS).GetNormalized());
	}

	// ---------- 3) fundido corto desde la pose anterior cuando la animacion cambia de golpe
	if (bSalto)
	{
		Foto = PrevSalida; TFundido = 0.f; DurFundido = FMath::Clamp(D.Mezcla, 0.12f, 0.45f);
		// si el actor tambien se movio, la pose de partida se re-expresa para que quede quieta en el mundo
		if (Padre.IsValidIndex(IRaiz) && Padre[IRaiz] == INDEX_NONE) Foto[IRaiz] = Foto[IRaiz] * PrevMundo * D.Mundo.Inverse();
	}
	TArray<FTransform> Out = Cur;
	if (TFundido < DurFundido)
	{
		TFundido += Dt;
		const float a = TSuave(TFundido / DurFundido);
		for (int32 i = 0; i < N; ++i) Out[i] = TMezcla(Foto[i], Cur[i], a);
	}
	PrevFuente = S; PrevSalida = Out; PrevPelvisMundo = PelvisMundo; PrevMundo = D.Mundo;

	// ---------- 3b) andar: piernas, pelvis, torso y brazos de una caminata con peso (solo mientras camina o gira)
	if (bPiernas) Andar(Out);

	// ---------- 4) pose al contexto de salida
	const FBoneContainer& BC = Output.Pose.GetBoneContainer();
	for (FCompactPoseBoneIndex C : Output.Pose.ForEachBoneIndex())
	{
		const int32 M = BC.MakeMeshPoseIndex(C).GetInt();
		if (Out.IsValidIndex(M)) Output.Pose[C] = Out[M];
	}

	// ---------- 5) capa de vida en espacio de componente
	auto Comp = [&BC](int32 M) { return M == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(M)); };
	FCSPose<FCompactPose> CS; CS.InitPose(Output.Pose);
	auto Aplicar = [&CS](FCompactPoseBoneIndex C, const FQuat& Q)
	{
		if (C.GetInt() == INDEX_NONE || Q.Equals(FQuat::Identity, 1.e-5f)) return;
		FTransform T = CS.GetComponentSpaceTransform(C);
		T.SetRotation((Q * T.GetRotation()).GetNormalized());
		TArray<FBoneTransform, TInlineAllocator<1>> X; X.Add(FBoneTransform(C, T));
		CS.LocalBlendCSBoneTransforms(X, 1.f);
	};
	// v22: postura base (pelvis, columna, claviculas, piernas con los pies plantados) antes de la capa de vida
	static IConsoleVariable* CVPost = IConsoleManager::Get().RegisterConsoleVariable(TEXT("atm.Postura"), 1, TEXT("ATEMPORAL: 1 = capa correctiva de postura de los personajes (0 = apagada, para comparar)"));
	const bool bPost = CVPost->GetInt() != 0;
	if (bPost) Postura(CS, BC, bTeleport);
	auto Gira = [this](float G) { return FQuat(TUp, -FMath::DegreesToRadians(G)); };       // + = hacia el lado del yaw positivo
	auto Inclina = [this](float G) { return FQuat(Lado, FMath::DegreesToRadians(G)); };     // + = hacia adelante
	auto Ladea = [this](float G) { return FQuat(Frente, FMath::DegreesToRadians(G)); };
	auto Dir = [this](float Y, float P)
	{
		const float y = FMath::DegreesToRadians(Y), p = FMath::DegreesToRadians(P);
		return Frente * FMath::Cos(p) * FMath::Cos(y) + Lado * FMath::Cos(p) * FMath::Sin(y) + TUp * FMath::Sin(p);
	};
	const FCompactPoseBoneIndex CSp1 = Comp(ISpine1), CSp2 = Comp(ISpine2), CNeck = Comp(INeck), CHead = Comp(IHead);
	const float W = FMath::Clamp(D.PesoMirada, 0.f, 1.f);

	// al ser llamado: el peso va un poco hacia adelante antes de levantarse
	PreviaS = FMath::FInterpTo(PreviaS, FMath::Clamp(D.Previa, 0.f, 1.f), Dt, 5.f);
	if (PreviaS > 0.01f)
	{
		const FVector EjeAdel = FVector::CrossProduct(TUp, Frente).GetSafeNormal();
		if (CSp1.GetInt() != INDEX_NONE) Aplicar(CSp1, FQuat(EjeAdel, FMath::DegreesToRadians(3.5f * PreviaS)));
		if (CSp2.GetInt() != INDEX_NONE) Aplicar(CSp2, FQuat(EjeAdel, FMath::DegreesToRadians(2.f * PreviaS)));
	}

	// tronco: postura, respiracion y giro del torso solo si hace falta
	if (CSp1.GetInt() != INDEX_NONE) Aplicar(CSp1, Gira(D.Postura.X * 0.6f + D.Torso * W * 0.5f) * Ladea(D.Postura.Y * 0.6f) * Inclina(D.Postura.Z * 0.6f + 0.35f * D.Respira));
	if (CSp2.GetInt() != INDEX_NONE) Aplicar(CSp2, Gira(D.Postura.X * 0.4f + D.Torso * W * 0.5f) * Ladea(D.Postura.Y * 0.4f) * Inclina(D.Postura.Z * 0.4f - 0.45f * D.Respira));

	// cabeza: desde donde ya mira la animacion hasta donde quiere mirar (repartido entre torso alto, cuello y cabeza)
	float Yc = 0.f, Pc = 0.f;
	const FCompactPoseBoneIndex COjo[2] = { Comp(IOjo[0]), Comp(IOjo[1]) };
	const bool bOjos = COjo[0].GetInt() != INDEX_NONE && COjo[1].GetInt() != INDEX_NONE;
	if (CHead.GetInt() != INDEX_NONE && bOjos)
	{
		const FVector H = CS.GetComponentSpaceTransform(CHead).GetLocation();
		const FVector E = (CS.GetComponentSpaceTransform(COjo[0]).GetLocation() + CS.GetComponentSpaceTransform(COjo[1]).GetLocation()) * 0.5f;
		const FVector F = (E - H).GetSafeNormal();
		Yc = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(F, Lado), FVector::DotProduct(F, Frente)));
		Pc = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(F.Z, -1.f, 1.f))) - PitchCaraRef;
	}
	const float dY = FMath::Clamp(FMath::FindDeltaAngleDegrees(Yc, D.CabezaYaw) * W, -60.f, 60.f);
	const float dP = FMath::Clamp((D.CabezaPitch - Pc) * W, -25.f, 25.f);
	const FVector Antes = Dir(Yc, Pc), Despues = Dir(Yc + dY, Pc + dP - D.Cabeceo);
	const FQuat QLook = TEntre(Antes, Despues);
	const FQuat QRoll(Despues, FMath::DegreesToRadians(D.Ladeo));
	if (CSp2.GetInt() != INDEX_NONE) Aplicar(CSp2, FQuat::Slerp(FQuat::Identity, QLook, 0.1f));
	if (CNeck.GetInt() != INDEX_NONE) Aplicar(CNeck, FQuat::Slerp(FQuat::Identity, QLook, 0.35f));
	if (CHead.GetInt() != INDEX_NONE) Aplicar(CHead, FQuat::Slerp(FQuat::Identity, QRoll, 0.8f) * FQuat::Slerp(FQuat::Identity, QLook, 0.55f));

	// ojos: lo que la cabeza no cubre (con limite natural)
	const float Yf = Yc + dY, Pf = Pc + dP - D.Cabeceo;
	const float eY = FMath::Clamp(FMath::FindDeltaAngleDegrees(Yf, D.OjoYaw), -24.f, 24.f);
	const float eP = FMath::Clamp(D.OjoPitch - Pf, -16.f, 11.f);
	const FQuat QOjo = TEntre(Dir(Yf, Pf), Dir(Yf + eY, Pf + eP));
	for (int32 k = 0; k < 2; ++k) Aplicar(COjo[k], QOjo);

	// parpados: rotan alrededor del ojo
	if (D.Parpadeo > 0.01f && bOjos)
	{
		for (int32 k = 0; k < 2; ++k)
		{
			const FVector Piv = CS.GetComponentSpaceTransform(COjo[k]).GetLocation();
			const FVector Eje = Lado;
			for (int32 j = 0; j < 2; ++j)
			{
				const int32 I = j == 0 ? IParpSup[k] : IParpInf[k];
				if (I == INDEX_NONE) continue;
				const FCompactPoseBoneIndex C = Comp(I);
				if (C.GetInt() == INDEX_NONE) continue;
				const float Ang = (j == 0 ? -D.ParpSup : D.ParpInf) * D.Parpadeo;
				const FQuat Q(Eje.GetSafeNormal(), FMath::DegreesToRadians(Ang));
				FTransform T = CS.GetComponentSpaceTransform(C);
				T.SetLocation(Piv + Q.RotateVector(T.GetLocation() - Piv));
				T.SetRotation((Q * T.GetRotation()).GetNormalized());
				TArray<FBoneTransform, TInlineAllocator<1>> X; X.Add(FBoneTransform(C, T));
				CS.LocalBlendCSBoneTransforms(X, 1.f);
			}
		}
	}

	// v22: las manos vuelven a lo que tocaban (muslo, escritorio, carpeta) despues de los cambios de tronco y hombros
	if (bPost) ManosIK(CS, BC);

	// v20: la mano no se hunde en el muslo (manos en los bolsillos o apoyadas en el regazo): si la muneca o los dedos
	// quedan dentro del volumen del muslo, el brazo se abre lo justo desde el hombro (con un margen, la ropa cede un poco)
	static IConsoleVariable* CVManos = IConsoleManager::Get().RegisterConsoleVariable(TEXT("atm.ManosMuslo"), 1, TEXT("ATEMPORAL: 1 = la mano no se hunde en el muslo (0 = apagado, para comparar)"));
	if (bPiernas && CVManos->GetInt() != 0)
	{
		for (int32 k = 0; k < 2; ++k)
		{
			const FCompactPoseBoneIndex CB = Comp(IBrazo[k]), CA = Comp(IAntebrazo[k]), CM = Comp(IMano[k]), CD = Comp(IDedoMano[k]);
			FVector Obj = FVector::ZeroVector;
			if (CB.GetInt() != INDEX_NONE && CA.GetInt() != INDEX_NONE && CM.GetInt() != INDEX_NONE)
			{
				const FVector Fa = CS.GetComponentSpaceTransform(CA).GetLocation(), Mn = CS.GetComponentSpaceTransform(CM).GetLocation();
				const FVector Dd = CD.GetInt() != INDEX_NONE ? CS.GetComponentSpaceTransform(CD).GetLocation() : Mn + (Mn - Fa).GetSafeNormal() * 7.f;
				const FVector Pts[3] = { Mn, (Mn + Dd) * 0.5f, Dd };
				float Peor = 0.f;
				for (int32 j = 0; j < 2; ++j)
				{
					const FCompactPoseBoneIndex CT = Comp(IMuslo[j]), CP = Comp(IPant[j]);
					if (CT.GetInt() == INDEX_NONE || CP.GetInt() == INDEX_NONE) continue;
					const FVector A = CS.GetComponentSpaceTransform(CT).GetLocation(), Bk = CS.GetComponentSpaceTransform(CP).GetLocation();
					// de pie (muslo vertical) el muslo con el pantalon es mas ancho que lo que hace falta sentado con las manos en el regazo
					const float Vert = FMath::Clamp((FMath::Abs((Bk - A).GetSafeNormal().Z) - 0.5f) / 0.4f, 0.f, 1.f);
					const float R0 = FMath::Lerp(7.f, 10.f, Vert), R1 = FMath::Lerp(5.f, 7.5f, Vert), Cede = FMath::Lerp(1.2f, 0.5f, Vert);
					for (const FVector& P : Pts)
					{
						const FVector Cc = FMath::ClosestPointOnSegment(P, A, Bk);
						const float t = FMath::Clamp(FVector::Dist(A, Cc) / FMath::Max(1.f, FVector::Dist(A, Bk)), 0.f, 1.f);
						const float Hace = FMath::Lerp(R0, R1, t) + 1.6f - Cede;     // radio del muslo + medio espesor de mano - lo que cede la ropa
						const FVector Dv = P - Cc; const float Dist = Dv.Size();
						const float Pen = Hace - Dist;
						if (Pen > Peor && Dist > 0.1f) { Peor = Pen; Obj = Dv / Dist * Pen; }
					}
				}
				// v21: cadera y gluteos (de pie el antebrazo o la mano se metian en la cadera o por detras, en la cola):
				// volumen eliptico alrededor de la pelvis, mas ancho de costado que de frente
				{
					const FCompactPoseBoneIndex CPel = Comp(IPelvis), CSp = Comp(ISpine1), CT0 = Comp(IMuslo[0]), CT1 = Comp(IMuslo[1]);
					if (CPel.GetInt() != INDEX_NONE && CSp.GetInt() != INDEX_NONE && CT0.GetInt() != INDEX_NONE && CT1.GetInt() != INDEX_NONE)
					{
						const FVector Pel = CS.GetComponentSpaceTransform(CPel).GetLocation(), Sp = CS.GetComponentSpaceTransform(CSp).GetLocation();
						const FVector M0 = CS.GetComponentSpaceTransform(CT0).GetLocation(), M1 = CS.GetComponentSpaceTransform(CT1).GetLocation();
						const FVector Eje = (Sp - Pel).GetSafeNormal();
						FVector Lat = (M1 - M0); Lat -= Eje * FVector::DotProduct(Lat, Eje);
						const float Ancho = Lat.Size(); Lat = Lat.GetSafeNormal();
						const FVector Fr = FVector::CrossProduct(Eje, Lat).GetSafeNormal();
						if (Ancho > 5.f && !Lat.IsZero() && !Fr.IsZero())
						{
							const float Rl = Ancho * 0.5f + 9.f, Rf = 12.f;
							const FVector A = Pel - Eje * 12.f, Bk = Sp;               // los gluteos bajan mas que el hueso de la pelvis
							const FVector Sh = CS.GetComponentSpaceTransform(CB).GetLocation();
							const FVector Ptos[5] = { (Fa + Mn) * 0.5f, Mn, (Mn + Dd) * 0.5f, Dd, Fa + (Mn - Fa) * 0.25f };
							for (const FVector& P : Ptos)
							{
								const FVector Cc = FMath::ClosestPointOnSegment(P, A, Bk);
								FVector Dv = P - Cc; Dv -= Eje * FVector::DotProduct(Dv, Eje);
								const float Dist = Dv.Size(); if (Dist < 0.5f) continue;
								const float vl = FVector::DotProduct(Dv, Lat), vf = FVector::DotProduct(Dv, Fr);
								const float q = FMath::Sqrt(FMath::Square(vl / Rl) + FMath::Square(vf / Rf));
								const float Borde = Dist / FMath::Max(q, 0.01f);
								const float Pen = Borde + 1.4f - 0.6f - Dist;
								if (Pen <= 0.f) continue;
								// lo que hay que mover la mano para que ese punto del brazo salga (palanca desde el hombro)
								const float Pal = FVector::Dist(Sh, Mn) / FMath::Max(10.f, FVector::Dist(Sh, P));
								if (Pen * Pal > Peor) { Peor = Pen * Pal; Obj = Dv / Dist * Pen * Pal; }
							}
						}
					}
				}
				if (!Obj.IsZero()) Obj = Obj.GetClampedToMaxSize(14.f);
			}
			CorrMano[k] = bTeleport ? Obj : FMath::VInterpTo(CorrMano[k], Obj, Dt, Obj.SizeSquared() > CorrMano[k].SizeSquared() ? 14.f : 6.f);
			if (CorrMano[k].SizeSquared() > 0.01f && CB.GetInt() != INDEX_NONE && CM.GetInt() != INDEX_NONE)
			{
				const FVector Sh = CS.GetComponentSpaceTransform(CB).GetLocation(), Mn = CS.GetComponentSpaceTransform(CM).GetLocation();
				Aplicar(CB, TEntre((Mn - Sh).GetSafeNormal(), (Mn + CorrMano[k] - Sh).GetSafeNormal()));
			}
		}
	}

	// boca
	const FCompactPoseBoneIndex CJaw = Comp(IJaw), CLab = Comp(ILabio);
	if (D.Mandibula > 0.05f && CJaw.GetInt() != INDEX_NONE && CLab.GetInt() != INDEX_NONE)
	{
		const FVector J = CS.GetComponentSpaceTransform(CJaw).GetLocation(), Lb = CS.GetComponentSpaceTransform(CLab).GetLocation();
		const FVector v = (Lb - J).GetSafeNormal();
		FVector p = -TUp - v * FVector::DotProduct(v, -TUp);
		if (p.Normalize())
		{
			const float a = FMath::DegreesToRadians(D.Mandibula);
			Aplicar(CJaw, TEntre(v, v * FMath::Cos(a) + p * FMath::Sin(a)));
		}
	}

	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);

	// v19: pecho, cuello y cabeza no pueden saltar de un cuadro al otro (cambio de clip sin fundido, mirada que cambia
	// de golpe): se limita la velocidad angular local; los giros normales (mas lentos) pasan intactos
	{
		const int32 Ix[3] = { ISpine2, INeck, IHead };
		const float MaxVel[3] = { 200.f, 260.f, 320.f };      // grados por segundo
		for (int32 k = 0; k < 3; ++k)
		{
			const FCompactPoseBoneIndex C = Comp(Ix[k]);
			if (C.GetInt() == INDEX_NONE) continue;
			FQuat Q = Output.Pose[C].GetRotation();
			if (bPrevLim && !bTeleport)
			{
				const float Ang = FMath::RadiansToDegrees(PrevLim[k].AngularDistance(Q));
				const float Max = MaxVel[k] * Dt;
				if (Ang > Max && Ang > 0.01f) { Q = FQuat::Slerp(PrevLim[k], Q, Max / Ang).GetNormalized(); Output.Pose[C].SetRotation(Q); }
			}
			PrevLim[k] = Q;
		}
		bPrevLim = true;
	}
	return true;
}


// ======================================================================== v22: postura (capa correctiva por personaje)
// Diagnostico: las animaciones de Trabajo se generaron sobre el esqueleto propio de cada personaje (no hay retargeting),
// moviendo solo el hueso Spine (toda la columna se doblaba como un bloque), sin tocar pelvis ni claviculas (hombros en la
// altura del escaneo, mas altos que en Familia) y con los codos casi rectos de pie. Sentados, algunos quedaban con la pelvis
// varios cm por encima del asiento. Esta capa corrige eso sobre la pose que ya se ve, sin cambiar las animaciones:
//  sentado: la pelvis baja hasta apoyar (medido contra la silla real) y bascula atras; la flexion se reparte entre spine,
//           spine1, spine2 y cuello; la cabeza conserva hacia donde miraba; los pies quedan plantados (IK de pierna) y las
//           manos quedan sobre lo que tocaban (IK de brazo relativo al muslo).
//  siempre: claviculas que descansan (mas abajo y un poco adelante, distinto de cada lado).
//  de pie: codos y brazos que no quedan trabados, y un cambio de peso lento de un pie al otro (pies plantados).
static void TIK2(FCSPose<FCompactPose>& CS, FCompactPoseBoneIndex CA, FCompactPoseBoneIndex CB, FCompactPoseBoneIndex CC, const FVector& Obj, const FVector& PoloDir, float Peso)
{
	if (CA.GetInt() == INDEX_NONE || CB.GetInt() == INDEX_NONE || CC.GetInt() == INDEX_NONE || Peso <= 0.001f) return;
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
	const FVector T = FMath::Lerp(C, Obj, FMath::Clamp(Peso, 0.f, 1.f));
	FVector Dir = T - A; float D = Dir.Size(); if (D < 1.f) return; Dir /= D;
	D = FMath::Clamp(D, FMath::Abs(La - Lb) + 0.5f, (La + Lb) * 0.9985f);
	FVector Polo = PoloDir - Dir * FVector::DotProduct(PoloDir, Dir);
	if (!Polo.Normalize()) { Polo = (B - A) - Dir * FVector::DotProduct(B - A, Dir); if (!Polo.Normalize()) return; }
	const float CosA = FMath::Clamp((La * La + D * D - Lb * Lb) / (2.f * La * D), -1.f, 1.f);
	const FVector Bn = A + Dir * (La * CosA) + Polo * (La * FMath::Sqrt(FMath::Max(0.f, 1.f - CosA * CosA)));
	Rot(CA, FQuat::FindBetweenNormals((B - A).GetSafeNormal(), (Bn - A).GetSafeNormal()));
	const FVector B2 = Pos(CB), C2 = Pos(CC);
	Rot(CB, FQuat::FindBetweenNormals((C2 - B2).GetSafeNormal(), ((A + Dir * D) - B2).GetSafeNormal()));
}

void FATMTrabProxy::Postura(FCSPose<FCompactPose>& CS, const FBoneContainer& BC, bool bTeleport)
{
	if (!bPiernas || !bParams) return;
	auto Comp = [&BC](int32 M) { return M == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(M)); };
	auto Ok = [](FCompactPoseBoneIndex C) { return C.GetInt() != INDEX_NONE; };
	auto TC = [&CS](FCompactPoseBoneIndex C) { return CS.GetComponentSpaceTransform(C); };
	auto Pos = [&CS](FCompactPoseBoneIndex C) { return CS.GetComponentSpaceTransform(C).GetLocation(); };
	auto Aplicar = [&CS](FCompactPoseBoneIndex C, const FQuat& Q)
	{
		if (C.GetInt() == INDEX_NONE || Q.Equals(FQuat::Identity, 1.e-6f)) return;
		FTransform T = CS.GetComponentSpaceTransform(C); T.SetRotation((Q * T.GetRotation()).GetNormalized());
		TArray<FBoneTransform, TInlineAllocator<1>> X; X.Add(FBoneTransform(C, T)); CS.LocalBlendCSBoneTransforms(X, 1.f);
	};
	auto Poner = [&CS](FCompactPoseBoneIndex C, const FTransform& T)
	{
		if (C.GetInt() == INDEX_NONE) return;
		TArray<FBoneTransform, TInlineAllocator<1>> X; X.Add(FBoneTransform(C, T)); CS.LocalBlendCSBoneTransforms(X, 1.f);
	};
	auto Inclina = [this](float G) { return FQuat(Lado, FMath::DegreesToRadians(G)); };     // + = hacia adelante
	auto Ladea = [this](float G) { return FQuat(Frente, FMath::DegreesToRadians(G)); };
	const FCompactPoseBoneIndex CPel = Comp(IPelvis), CSp = Comp(ISpine), CSp1 = Comp(ISpine1), CSp2 = Comp(ISpine2), CNeck = Comp(INeck), CHead = Comp(IHead);
	FCompactPoseBoneIndex CMus[2] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, CPan[2] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, CPie[2] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, CClav[2] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, CBra[2] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, CAnt[2] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, CMan[2] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) };
	for (int32 k = 0; k < 2; ++k)
	{
		CMus[k] = Comp(IMuslo[k]); CPan[k] = Comp(IPant[k]); CPie[k] = Comp(IPie[k]);
		CClav[k] = Comp(IClav[k]); CBra[k] = Comp(IBrazo[k]); CAnt[k] = Comp(IAntebrazo[k]); CMan[k] = Comp(IMano[k]);
		if (!Ok(CMus[k]) || !Ok(CPan[k]) || !Ok(CPie[k]) || !Ok(CBra[k]) || !Ok(CAnt[k]) || !Ok(CMan[k])) { WObjMano = 0.f; return; }
	}
	if (!Ok(CPel) || !Ok(CSp1) || !Ok(CSp2) || !Ok(CNeck) || !Ok(CHead)) { WObjMano = 0.f; return; }
	Reloj22 += Dt;

	// ---- sentado / de pie, leido de la pose (muslos horizontales con rodilla doblada = sentado)
	float sRaw = 0.f, pRaw = 0.f;
	for (int32 k = 0; k < 2; ++k)
	{
		const FVector V = (Pos(CPan[k]) - Pos(CMus[k])).GetSafeNormal(), W = (Pos(CPie[k]) - Pos(CPan[k])).GetSafeNormal();
		const float Rod = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(V, W), -1.f, 1.f)));
		sRaw += 0.5f * FMath::Clamp((0.8f - FMath::Abs(V.Z)) / 0.35f, 0.f, 1.f) * FMath::Clamp((Rod - 35.f) / 30.f, 0.f, 1.f);
		pRaw += 0.5f * FMath::Clamp((FMath::Abs(V.Z) - 0.88f) / 0.08f, 0.f, 1.f) * FMath::Clamp((25.f - Rod) / 15.f, 0.f, 1.f);
	}
	pRaw *= 1.f - FMath::Clamp(WAndar * 1.5f, 0.f, 1.f);
	// en las transiciones (levantarse, sentarse, girar) manda la animacion: la correccion se retira y vuelve al calmarse
	QuietoS = bTeleport ? 1.f : FMath::FInterpTo(QuietoS, 1.f - TSuave((Actividad - 15.f) / 30.f), Dt, 4.f);
	sRaw *= QuietoS;
	SentS = bTeleport ? sRaw : FMath::FInterpTo(SentS, sRaw, Dt, 5.f);
	ParadoS = bTeleport ? pRaw : FMath::FInterpTo(ParadoS, pRaw, Dt, 2.5f);
	HablaS = FMath::FInterpTo(HablaS, D.bHabla ? 1.f : 0.f, Dt, 2.f);

	// ---- lo que hay que conservar: pies, rodillas (direccion), cabeza, y que tocaban las manos
	FTransform Pie0[2], Man0[2], Rel[2]; FVector Polo[2]; int32 Mus[2] = { -1, -1 };
	for (int32 k = 0; k < 2; ++k)
	{
		Pie0[k] = TC(CPie[k]);
		const FVector Hp = Pos(CMus[k]), Kn = Pos(CPan[k]), Ft = Pie0[k].GetLocation();
		Polo[k] = Kn - FMath::ClosestPointOnInfiniteLine(Hp, Ft, Kn);
		if (Polo[k].SizeSquared() < 0.25f) Polo[k] = Frente;
		Man0[k] = TC(CMan[k]);
		float Mejor = 18.f;
		for (int32 j = 0; j < 2; ++j)
		{
			const float d = FVector::Dist(Man0[k].GetLocation(), FMath::ClosestPointOnSegment(Man0[k].GetLocation(), Pos(CMus[j]), Pos(CPan[j])));
			if (d < Mejor) { Mejor = d; Mus[k] = j; }
		}
		if (Mus[k] >= 0) Rel[k] = Man0[k] * TC(CMus[Mus[k]]).Inverse();
	}
	const FQuat Cabeza0 = TC(CHead).GetRotation();
	bool bTronco = false;

	// ---- sentado: apoyar la pelvis, bascularla atras y repartir la flexion en la columna
	if (SentS > 0.01f)
	{
		const float Gap = D.GapAsiento;
		const float Obj = (Gap > 0.f && Gap < 25.f) ? FMath::Clamp(Gap - 9.5f, 0.f, 7.f) : 0.f;
		HundirS = bTeleport ? Obj : FMath::FInterpTo(HundirS, Obj, Dt, 1.5f);
		const float s = SentS;
		FTransform P = TC(CPel);
		P.AddToTranslation(-TUp * (HundirS * s));
		P.SetRotation((Inclina(-PTilt * s) * Ladea(PLadoSent * s) * P.GetRotation()).GetNormalized());
		Poner(CPel, P);
		if (Ok(CSp)) Aplicar(CSp, Inclina(PFlex[0] * s));
		Aplicar(CSp1, Inclina(PFlex[1] * s) * Ladea(-0.55f * PLadoSent * s));
		Aplicar(CSp2, Inclina(PFlex[2] * s) * Ladea(-0.45f * PLadoSent * s));
		Aplicar(CNeck, Inclina(PCuello * s));
		bTronco = true;
	}
	// ---- de pie y quieto: el peso pasa lento de un pie al otro (la pelvis acompana, el pecho queda casi derecho)
	if (ParadoS > 0.01f)
	{
		const float sh = FMath::Sin(2.f * PI * Reloj22 / PPeriodo + PFase) * 0.75f + 0.25f * FMath::Sin(2.f * PI * Reloj22 / (PPeriodo * 0.43f) + 2.f * PFase);
		const float w = ParadoS;
		FTransform P = TC(CPel);
		P.AddToTranslation(Izq * (1.3f * sh * w) - TUp * (0.35f * FMath::Abs(sh) * w));
		P.SetRotation((Ladea(-2.f * sh * w) * P.GetRotation()).GetNormalized());
		Poner(CPel, P);
		Aplicar(CSp1, Ladea(1.1f * sh * w));
		Aplicar(CSp2, Ladea(0.7f * sh * w));
		bTronco = true;
	}
	// ---- piernas: los pies no se mueven (IK de dos huesos con la rodilla hacia donde ya apuntaba)
	if (bTronco)
	{
		for (int32 k = 0; k < 2; ++k)
		{
			FVector Pk = Polo[k];
			if (SentS > 0.01f) { const float m = Pk.Size(); Pk += (k == 0 ? Izq : -Izq) * (m * PRodilla * SentS); }
			TIK2(CS, CMus[k], CPan[k], CPie[k], Pie0[k].GetLocation(), Pk, 1.f);
			FTransform F = TC(CPie[k]); F.SetRotation(Pie0[k].GetRotation()); Poner(CPie[k], F);
		}
	}
	// ---- claviculas: hombros que descansan (abajo y apenas adelante), y al hablar acompanan un poco
	{
		const FVector U = (Pos(CNeck) - Pos(CSp1)).GetSafeNormal();
		for (int32 k = 0; k < 2; ++k)
		{
			if (!Ok(CClav[k])) continue;
			const FVector V = (Pos(CBra[k]) - Pos(CClav[k])).GetSafeNormal();
			FVector Ab = -U - V * FVector::DotProduct(-U, V); FVector Ad = Frente - V * FVector::DotProduct(Frente, V);
			if (!Ab.Normalize() || !Ad.Normalize()) continue;
			const float Habla = HablaS * 0.6f * FMath::Clamp(D.Mandibula / 6.f, 0.f, 1.f);
			const float a = FMath::DegreesToRadians(PClav[k] - Habla + 0.35f * D.Respira), p = FMath::DegreesToRadians(PProt[k] * (0.6f + 0.4f * SentS));
			FVector Vt = V * FMath::Cos(a) + Ab * FMath::Sin(a); Vt = (Vt * FMath::Cos(p) + Ad * FMath::Sin(p)).GetSafeNormal();
			Aplicar(CClav[k], FQuat::FindBetweenNormals(V, Vt));
		}
	}
	// ---- cabeza: conserva hacia donde miraba (la mirada la sigue manejando la capa de vida)
	if (bTronco)
	{
		FQuat Qc = Cabeza0 * TC(CHead).GetRotation().Inverse();
		Aplicar(CNeck, FQuat::Slerp(FQuat::Identity, Qc, 0.4f));
		Qc = Cabeza0 * TC(CHead).GetRotation().Inverse();
		Aplicar(CHead, FQuat::Slerp(FQuat::Identity, Qc, 0.85f));
	}
	// ---- de pie: brazos que cuelgan con peso (codo apenas doblado, brazo un poco adelante), distinto de cada lado
	if (ParadoS > 0.01f)
	{
		for (int32 k = 0; k < 2; ++k)
		{
			const FVector S0 = Pos(CBra[k]), E0 = Pos(CAnt[k]), H0 = Pos(CMan[k]);
			const FVector Ua = (E0 - S0).GetSafeNormal(), Fa = (H0 - E0).GetSafeNormal();
			const float Codo = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Ua, Fa), -1.f, 1.f)));
			const float w = ParadoS * FMath::Clamp((24.f - Codo) / 14.f, 0.f, 1.f);
			if (w < 0.01f) continue;
			FVector Ad = Frente - Ua * FVector::DotProduct(Frente, Ua);
			if (Ad.Normalize()) { const float b = FMath::DegreesToRadians(3.5f * w); Aplicar(CBra[k], FQuat::FindBetweenNormals(Ua, (Ua * FMath::Cos(b) + Ad * FMath::Sin(b)).GetSafeNormal())); }
			const FVector E1 = Pos(CAnt[k]), H1 = Pos(CMan[k]);
			const FVector F1 = (H1 - E1).GetSafeNormal();
			FVector Af = Frente - F1 * FVector::DotProduct(Frente, F1);
			if (Af.Normalize())
			{
				const float b = FMath::DegreesToRadians(PCodo * (k == 0 ? PCodoAsim : 2.f - PCodoAsim) * w);
				Aplicar(CAnt[k], FQuat::FindBetweenNormals(F1, (F1 * FMath::Cos(b) + Af * FMath::Sin(b)).GetSafeNormal()));
			}
		}
	}
	// ---- objetivo de cada mano: lo que tocaba (relativo al muslo si estaba sobre la pierna); se resuelve al final
	for (int32 k = 0; k < 2; ++k) ObjMano[k] = Mus[k] >= 0 ? Rel[k] * TC(CMus[Mus[k]]) : Man0[k];
	WObjMano = SentS;
}

void FATMTrabProxy::ManosIK(FCSPose<FCompactPose>& CS, const FBoneContainer& BC)
{
	if (!bPiernas || WObjMano < 0.01f) return;
	auto Comp = [&BC](int32 M) { return M == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(M)); };
	for (int32 k = 0; k < 2; ++k)
	{
		const FCompactPoseBoneIndex CB = Comp(IBrazo[k]), CA = Comp(IAntebrazo[k]), CM = Comp(IMano[k]);
		if (CB.GetInt() == INDEX_NONE || CA.GetInt() == INDEX_NONE || CM.GetInt() == INDEX_NONE) continue;
		const FVector S = CS.GetComponentSpaceTransform(CB).GetLocation(), E = CS.GetComponentSpaceTransform(CA).GetLocation(), H = CS.GetComponentSpaceTransform(CM).GetLocation();
		const FVector Polo = E - FMath::ClosestPointOnInfiniteLine(S, H, E);
		TIK2(CS, CB, CA, CM, ObjMano[k].GetLocation(), Polo, WObjMano);
		FTransform T = CS.GetComponentSpaceTransform(CM);
		T.SetRotation(FQuat::Slerp(T.GetRotation(), ObjMano[k].GetRotation(), WObjMano).GetNormalized());
		TArray<FBoneTransform, TInlineAllocator<1>> X; X.Add(FBoneTransform(CM, T)); CS.LocalBlendCSBoneTransforms(X, 1.f);
	}
}

// ======================================================================== andar (v11)
// La caminata base de la secuencia es un ciclo en el lugar (pendulo de piernas, pie siempre igual, pelvis fija, brazos
// rectos y simetricos) y el actor avanza a velocidad constante: se veia mecanico y los pies patinaban.
// Aca los pies se plantan en el mundo y no se mueven mientras apoyan; cada paso va de talon a planta y despega de punta,
// las rodillas salen de un IK de dos huesos con la bisagra natural de cada pierna, la pelvis sube/baja, se corre hacia
// el pie de apoyo y rota con el paso, el torso contrarrota y los brazos acompanan con retraso y codos flojos.
// El ritmo sale de la velocidad real del cuerpo (que ahora arranca y frena de a poco), asi que pasos y avance coinciden.
static FVector TPlano(FVector V) { V.Z = 0.f; return V.GetSafeNormal(); }
static float TYaw(const FVector& V) { return FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X)); }
static FVector TDirYaw(float Y) { const float r = FMath::DegreesToRadians(Y); return FVector(FMath::Cos(r), FMath::Sin(r), 0.f); }
static FTransform TMezclaT(const FTransform& A, const FTransform& B, float a)
{
	FTransform R = A;
	R.SetLocation(FMath::Lerp(A.GetLocation(), B.GetLocation(), a));
	R.SetRotation(FQuat::Slerp(A.GetRotation(), B.GetRotation(), a).GetNormalized());
	return R;
}
// rotacion que lleva dos ejes locales (principal y secundario) a dos direcciones deseadas
static FQuat TBase2(const FVector& PL, const FVector& SL, const FVector& PD, const FVector& SD)
{
	auto Base = [](const FVector& P, const FVector& S) -> FQuat
	{
		const FVector X = P.GetSafeNormal();
		FVector Y = S - X * FVector::DotProduct(S, X);
		if (!Y.Normalize()) Y = FVector::CrossProduct(X, FMath::Abs(X.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector Z = FVector::CrossProduct(X, Y);
		return FQuat(FMatrix(X, Y, Z, FVector::ZeroVector));
	};
	return (Base(PD, SD) * Base(PL, SL).Inverse()).GetNormalized();
}

void FATMTrabProxy::Andar(TArray<FTransform>& Out)
{
	const int32 N = Out.Num();
	if (N != Padre.Num()) return;
	const FATMAndarCaracter& K = D.Car;
	const float Obj = FMath::Clamp(D.Andar, 0.f, 1.f);
	WAndar = Obj > WAndar ? FMath::Min(Obj, WAndar + Dt / 0.18f) : FMath::Max(Obj, WAndar - Dt / 0.30f);
	Reloj += Dt;

	auto CSAll = [this, N](const TArray<FTransform>& L, TArray<FTransform>& C)
	{
		C.SetNum(N);
		for (int32 i = 0; i < N; ++i) C[i] = Padre[i] == INDEX_NONE ? L[i] : L[i] * C[Padre[i]];
	};
	TArray<FTransform> G = Out, C;
	CSAll(G, C);
	auto SetCS = [&](int32 i, const FTransform& T)
	{
		G[i] = Padre[i] == INDEX_NONE ? T : T.GetRelativeTransform(C[Padre[i]]);
		G[i].NormalizeRotation();
		CSAll(G, C);
	};
	auto RotCS = [&](int32 i, const FQuat& Q)
	{
		if (i == INDEX_NONE) return;
		FTransform T = C[i]; T.SetRotation((Q * T.GetRotation()).GetNormalized()); SetCS(i, T);
	};

	const FTransform& M = D.Mundo;
	const float Esc = FMath::Max(0.01f, float(M.GetScale3D().Z));
	const FVector Up = TUp;
	const FVector Raiz = M.GetLocation();
	const float SueloZ = Raiz.Z;
	const FVector FwdW = TPlano(M.TransformVectorNoScale(Frente)), IzqW = TPlano(M.TransformVectorNoScale(Izq));
	if (!bAndarIni) { PrevRaiz = Raiz; bAndarIni = true; RA.Initialize(K.Semilla); }

	// ---- velocidad real del cuerpo y la que viene (trayectoria futura)
	FVector V = (Raiz - PrevRaiz) / Dt; V.Z = 0.f;
	const bool bTeleport = V.Size() * Dt > 50.f * Esc;
	if (bTeleport) { V = FVector::ZeroVector; if (Obj > 0.5f) WAndar = 1.f; }     // aparece caminando tras un corte (pantalla cubierta): ya en marcha
	PrevRaiz = Raiz;
	const float RapAnt = Rapidez;
	Rapidez = FMath::Lerp(Rapidez, float(V.Size()), 1.f - FMath::Exp(-Dt / 0.12f));
	Acel = FMath::Lerp(Acel, (Rapidez - RapAnt) / Dt, 1.f - FMath::Exp(-Dt / 0.2f));
	auto Pred = [&](float dt) -> FTransform
	{
		if (!D.bFut || dt <= 0.f) return FTransform(M.GetRotation(), Raiz + V * FMath::Max(dt, 0.f), M.GetScale3D());
		const float f = dt / 0.1f;
		if (f <= 1.f) return TMezclaT(M, D.Fut[0], f);
		const int32 i = FMath::Clamp(FMath::FloorToInt(f) - 1, 0, FATMTrabDatos::NFut - 2);
		return TMezclaT(D.Fut[i], D.Fut[i + 1], FMath::Clamp(f - 1.f - i, 0.f, 1.f));
	};
	auto VelPred = [&](float dt) { FVector d = Pred(dt + 0.1f).GetLocation() - Pred(dt).GetLocation(); d.Z = 0.f; return float(d.Size()) / 0.1f; };
	const float VFut = FMath::Max(VelPred(0.f), VelPred(0.25f));
	const bool bMov = WAndar > 0.01f && (Rapidez > 12.f * Esc || VFut > 15.f * Esc);
	Mover = FMath::FInterpTo(Mover, bMov ? FMath::Clamp(FMath::Max(Rapidez, VFut) / (75.f * Esc), 0.f, 1.f) : 0.f, Dt, 5.f);

	// ---- lo que se aprende de la animacion original: bisagra de las rodillas y pose de pie (brazos al costado)
	if (WAndar < 0.01f)
	{
		// altura del tobillo y de la punta con el pie apoyado en el piso real (no la de la pose de referencia):
		// se aprende de cuadros de pie y quietos (o sentado y quieto si todavia no se paro), con los dos pies parejos
		{
			const float zL = C[IPie[0]].GetLocation().Z, zR = C[IPie[1]].GetLocation().Z;
			const float zT = 0.5f * (C[IDedo[0]].GetLocation().Z + C[IDedo[1]].GetLocation().Z);
			const float Mov = FMath::Abs(zL - PrevTobZ[0]) + FMath::Abs(zR - PrevTobZ[1]);
			PrevTobZ[0] = zL; PrevTobZ[1] = zR;
			bool bDePieSrc = true;
			for (int32 k = 0; k < 2; ++k)
			{
				const FVector H = C[IMuslo[k]].GetLocation(), A = C[IPie[k]].GetLocation();
				if (FVector::Dist(H, A) < 0.93f * (L1[k] + L2[k]) || H.Z - A.Z < 0.85f * (L1[k] + L2[k])) bDePieSrc = false;
			}
			const bool bQuieto = Mov < 0.15f && FMath::Abs(zL - zR) < 0.8f && zL > 1.f && zL < 25.f;
			if (bQuieto && (bDePieSrc || !bAltPie))
			{
				const float zA = 0.5f * (zL + zR);
				if (!bAltSrc || (bDePieSrc && !bAltPie)) { AltTobillo = zA; AltPunta = FMath::Clamp(zT, 0.3f, 12.f); }
				else
				{
					const float k = 1.f - FMath::Exp(-Dt / 0.5f);
					AltTobillo = FMath::Lerp(AltTobillo, zA, k);
					AltPunta = FMath::Lerp(AltPunta, FMath::Clamp(zT, 0.3f, 12.f), k);
				}
				bAltSrc = true; if (bDePieSrc) bAltPie = true;
			}
		}
		for (int32 k = 0; k < 2; ++k)
		{
			const FVector H = C[IMuslo[k]].GetLocation(), Kn = C[IPant[k]].GetLocation(), A = C[IPie[k]].GetLocation();
			const FVector d1 = (Kn - H).GetSafeNormal(), d2 = (A - Kn).GetSafeNormal();
			FVector n = FVector::CrossProduct(d1, d2);
			if (n.Size() > 0.4f && FVector::DotProduct(n.GetSafeNormal(), -Lado) > 0.6f)
			{
				n.Normalize();
				BisagraMuslo[k] = C[IMuslo[k]].GetRotation().UnrotateVector(n);
				BisagraPant[k] = C[IPant[k]].GetRotation().UnrotateVector(n);
				bBisagra = true;
			}
		}
		bool bDePie = true;          // de pie de verdad: las dos piernas casi estiradas y la pelvis bien arriba de los tobillos
		for (int32 k = 0; k < 2; ++k)
		{
			const FVector H = C[IMuslo[k]].GetLocation(), A = C[IPie[k]].GetLocation();
			if (FVector::Dist(H, A) < 0.93f * (L1[k] + L2[k]) || H.Z - A.Z < 0.85f * (L1[k] + L2[k])) bDePie = false;
		}
		if (Obj < 0.01f && bDePie)
		{
			bool bBrazosAbajo = true;
			for (int32 k = 0; k < 2; ++k)
			{
				const float LB = FVector::Dist(C[IBrazo[k]].GetLocation(), C[IAntebrazo[k]].GetLocation()) + FVector::Dist(C[IAntebrazo[k]].GetLocation(), C[IMano[k]].GetLocation());
				if (C[IMano[k]].GetLocation().Z > C[IBrazo[k]].GetLocation().Z - 0.6f * LB) bBrazosAbajo = false;
			}
			if (bBrazosAbajo)
			{
				FotoPelvis = C[IPelvis];
				FotoBrazos.SetNum(8);
				for (int32 k = 0; k < 2; ++k) { FotoBrazos[k * 4 + 0] = Out[IClav[k]]; FotoBrazos[k * 4 + 1] = Out[IBrazo[k]]; FotoBrazos[k * 4 + 2] = Out[IAntebrazo[k]]; FotoBrazos[k * 4 + 3] = Out[IMano[k]]; }
				bFoto = true; bFotoProv = false;
			}
		}
	}

	const float HalfW = MedioAncho * K.Ancho * Esc;
	auto Sig = [](int32 k) { return k == 0 ? 1.f : -1.f; };
	auto IdealEn = [&](float dt, int32 k, float Adel, FVector& P, float& Yw)
	{
		const FTransform R = Pred(dt);
		const FVector f = TPlano(R.TransformVectorNoScale(Frente)), l = TPlano(R.TransformVectorNoScale(Izq));
		P = R.GetLocation() + f * Adel + l * (Sig(k) * HalfW); P.Z = SueloZ;
		const float pr = FMath::DegreesToRadians(K.Punta);
		Yw = TYaw(f * FMath::Cos(pr) + l * (Sig(k) * FMath::Sin(pr)));
	};

	// ---- sin andar: los pies quedan donde los pone la animacion (listos para el primer paso)
	if ((WAndar < 0.001f && Obj < 0.001f) || bTeleport)
	{
		for (int32 k = 0; k < 2; ++k)
		{
			FATMPie& F = Pies[k];
			if (bTeleport) IdealEn(0.f, k, 0.f, F.P, F.Yaw);
			else
			{
				F.P = M.TransformPosition(C[IPie[k]].GetLocation()); F.P.Z = SueloZ;
				F.Yaw = TYaw(TPlano(M.TransformVectorNoScale(C[IDedo[k]].GetLocation() - C[IPie[k]].GetLocation())));
			}
			F.bApoyo = true; F.Th = 0.f; F.TApoyo = -10.f;
		}
		TUltPaso = Reloj - 2.f; GBrazo = 0.f; Hundir = 0.f; Mover = 0.f;
		if (bTeleport && VelPred(0.05f) > 30.f * Esc)
		{
			// aparece ya caminando: los pies arrancan en medio de un paso (uno adelante, el otro atras y por despegar)
			const FVector f = TPlano(Pred(0.1f).GetLocation() - Raiz).IsNearlyZero() ? FwdW : TPlano(Pred(0.1f).GetLocation() - Raiz);
			Pies[0].P += f * (16.f * Esc); Pies[1].P -= f * (16.f * Esc);
			Lider = 0; TUltPaso = Reloj - 0.1f; TProxDespegue = Reloj; Mover = 1.f; bPasoArranque = false;
		}
		if (!bTeleport) return;
	}
	if (!bFoto)
	{
		// aparecio caminando sin haber estado de pie: se parte de la pose actual y los brazos se promedian mientras camina
		// de pie segun el esqueleto de referencia (erguido), con las piernas casi estiradas sobre los tobillos apoyados
		FotoPelvis = RefPelvis;
		{
			const float Lp = 0.5f * (L1[0] + L2[0] + L1[1] + L2[1]);
			FotoPelvis.SetLocation(FVector(RefPelvis.GetLocation().X, RefPelvis.GetLocation().Y, AltTobillo + 0.975f * Lp + (RefPelvis.GetLocation().Z - RefMusloZ)));
		}
		FotoBrazos.SetNum(8);
		for (int32 k = 0; k < 2; ++k) { FotoBrazos[k * 4 + 0] = Out[IClav[k]]; FotoBrazos[k * 4 + 1] = Out[IBrazo[k]]; FotoBrazos[k * 4 + 2] = Out[IAntebrazo[k]]; FotoBrazos[k * 4 + 3] = Out[IMano[k]]; }
		bFoto = true; bFotoProv = true;
	}

	// ---- ritmo: largo de paso segun la velocidad (y la persona); cadencia = velocidad / largo
	const float LegScale = (L1[0] + L2[0]) / 85.f;
	auto Largo = [&](float v) { const float vm = v / (100.f * Esc); return FMath::Clamp((30.f + 28.f * vm) * K.Zancada * LegScale, 16.f, 72.f) * Esc; };
	const float VRef = FMath::Max(Rapidez, VFut);
	const float LPaso = Largo(VRef);
	const float TPaso = bMov ? FMath::Clamp(LPaso / FMath::Max(VRef, 25.f * Esc), 0.44f, 0.74f) : 0.52f;
	TPasoAct = FMath::Lerp(TPasoAct, TPaso, 1.f - FMath::Exp(-Dt / 0.25f));

	// ---- pies en el aire: el destino se recalcula con la trayectoria hasta poco antes de apoyar
	auto Destino = [&](int32 k, FATMPie& F)
	{
		const float dtS = FMath::Max(0.f, F.TIni + F.Dur - Reloj);
		const float vS = VelPred(dtS);
		const float Adel = 0.52f * Largo(vS) * F.Var * FMath::Clamp(vS / (25.f * Esc), 0.f, 1.f) * (bPasoArranque ? 0.7f : 1.f);
		IdealEn(dtS, k, Adel, F.PT, F.YawT);
		F.PT += TPlano(Pred(dtS).TransformVectorNoScale(Izq)) * (Sig(k) * F.VarLat * Esc);
	};
	for (int32 k = 0; k < 2; ++k)
	{
		FATMPie& F = Pies[k];
		if (F.bApoyo) continue;
		const float u = (Reloj - F.TIni) / F.Dur;
		if (u < 0.75f) Destino(k, F);
		if (u >= 1.f)
		{
			F.bApoyo = true; F.P = F.PT; F.Yaw = F.YawT; F.TApoyo = Reloj; F.Th = K.Talon;
			Lider = k; TUltPaso = Reloj; bPasoArranque = false;
			TProxDespegue = Reloj + (bMov ? 0.12f * TPasoAct : 0.12f);
		}
	}

	// ---- cuando despega el proximo pie
	if (Pies[0].bApoyo && Pies[1].bApoyo && WAndar > 0.05f)
	{
		int32 Elige = -1; float Dur = 0.42f, Alto = K.Despeje * Esc;
		float Err[2];
		for (int32 k = 0; k < 2; ++k)
		{
			FVector P; float Yw; IdealEn(0.15f, k, 0.f, P, Yw);
			Err[k] = FVector::Dist2D(Pies[k].P, P) + 0.45f * Esc * FMath::Abs(FMath::FindDeltaAngleDegrees(Pies[k].Yaw, Yw));
		}
		if (bMov)
		{
			if (Reloj - TUltPaso > 1.5f * TPasoAct)
			{
				// primer paso: el pie que quedo mas atras respecto de hacia donde va
				FVector Hacia = TPlano(Pred(0.4f).GetLocation() - Raiz); if (Hacia.IsNearlyZero()) Hacia = FwdW;
				Elige = FVector::DotProduct(Pies[0].P - Raiz, Hacia) <= FVector::DotProduct(Pies[1].P - Raiz, Hacia) ? 0 : 1;
				Dur = 0.42f; bPasoArranque = true;
			}
			else if (Reloj >= TProxDespegue) { Elige = 1 - Lider; Dur = FMath::Clamp(0.86f * TPasoAct * RA.FRandRange(0.96f, 1.05f), 0.3f, 0.55f); }
		}
		else
		{
			const int32 km = Err[0] > Err[1] ? 0 : 1;
			if (Err[km] > 9.f * Esc && Reloj - TUltPaso > 0.16f) { Elige = km; Dur = 0.44f; Alto *= 0.55f; }                         // giro en el lugar: pasos cortos
			else if (Err[km] > 4.f * Esc && Reloj - TUltPaso > 0.3f && Rapidez < 6.f * Esc && WAndar > 0.5f) { Elige = km; Dur = 0.5f; Alto *= 0.4f; }   // acomoda el ultimo paso
		}
		for (int32 k = 0; k < 2 && Elige < 0; ++k)        // el cuerpo se alejo demasiado de un pie apoyado
			if (FVector::Dist2D(Pies[k].P, Raiz) > LPaso * 1.1f + 25.f * Esc && Reloj - TUltPaso > 0.12f) { Elige = k; Dur = 0.36f; }
		if (Elige >= 0)
		{
			FATMPie& F = Pies[Elige];
			F.bApoyo = false; F.P0 = F.P; F.Yaw0 = F.Yaw; F.Th0 = F.Th; F.TIni = Reloj; F.Dur = Dur; F.Alto = Alto * RA.FRandRange(0.88f, 1.1f);
			F.Var = RA.FRandRange(0.95f, 1.05f); F.VarLat = RA.FRandRange(-1.2f, 1.2f);
			Destino(Elige, F);
		}
	}

	// ---- inclinacion del pie apoyado: talon -> planta -> (antes de despegar) talon arriba sobre la punta
	for (int32 k = 0; k < 2; ++k)
	{
		FATMPie& F = Pies[k];
		if (!F.bApoyo) continue;
		float th = K.Talon * (1.f - TSuave((Reloj - F.TApoyo) / 0.14f));
		if (bMov)
		{
			// despega poco despues de que apoye el otro pie: el talon empieza a subir antes, de a poco
			const FATMPie& O = Pies[1 - k];
			const float tLift = !O.bApoyo ? O.TIni + O.Dur + 0.12f * TPasoAct : (k != Lider ? TProxDespegue : 1e9f);
			const float tl = tLift - Reloj;
			if (tl < 0.3f) th = FMath::Min(th, -K.Despegue * TSuave(1.f - tl / 0.3f) * Mover);
		}
		F.Th = th;
	}

	// ---- geometria del pie en el mundo: pivote en la punta (talon arriba) o en el talon (punta arriba)
	const float hA = AltTobillo * Esc, bP = AdelPunta * Esc, hB = AltPunta * Esc, cT = AtrasTalon * Esc;
	FVector TobW[2], DirW[2], LatW[2]; float ThPie[2], Despeg[2];
	for (int32 k = 0; k < 2; ++k)
	{
		const FATMPie& F = Pies[k];
		FVector Gp; float Yw, Th, Lift = 0.f, uSw = 1.f;
		if (F.bApoyo) { Gp = F.P; Yw = F.Yaw; Th = F.Th; }
		else
		{
			const float u = FMath::Clamp((Reloj - F.TIni) / F.Dur, 0.f, 1.f); uSw = u;
			const float uh = u * u * u * (u * (u * 6.f - 15.f) + 10.f);
			Gp = FMath::Lerp(F.P0, F.PT, uh);
			Yw = F.Yaw0 + FMath::FindDeltaAngleDegrees(F.Yaw0, F.YawT) * uh;
			Th = FMath::Lerp(F.Th0, K.Talon, TSuave((u - 0.12f) / 0.88f));
			Lift = F.Alto * FMath::Pow(FMath::Sin(PI * u), 1.4f) * (1.f - 0.2f * u);
		}
		const FVector f = TDirYaw(Yw);
		const FQuat Qp(FVector::CrossProduct(f, Up).GetSafeNormal(), FMath::DegreesToRadians(Th));
		FVector Tob, Bola;
		if (Th < 0.f) { const FVector Piv = Gp + f * bP; Tob = Piv + Qp.RotateVector(-f * bP + Up * hA); Bola = Piv + Up * hB; }
		else { const FVector Piv = Gp - f * cT; Tob = Piv + Qp.RotateVector(f * cT + Up * hA); Bola = Piv + Qp.RotateVector(f * (cT + bP) + Up * hB); }
		Tob += Up * Lift; Bola += Up * Lift;
		TobW[k] = Tob; DirW[k] = (Bola - Tob).GetSafeNormal();
		const float sgnL = FVector::DotProduct(FVector::CrossProduct(Up, FwdW), IzqW) >= 0.f ? 1.f : -1.f;
		LatW[k] = FVector::CrossProduct(Up, f) * sgnL;
		ThPie[k] = Th; Despeg[k] = F.bApoyo ? 1.f : FMath::Max(0.f, 1.f - uSw / 0.25f);
	}

	// ---- pelvis: el peso pasa de un pie al otro
	const float ph = FMath::Clamp((Reloj - TUltPaso) / FMath::Max(TPasoAct, 0.3f), 0.f, 1.f);
	const float a = Mover;
	const float sg = Lider == 0 ? 1.f : -1.f;                    // +1: la pierna izquierda acaba de apoyar
	const float g = sg * FMath::Cos(PI * ph) * a;                 // +1: cadera izquierda adelante
	GBrazo += (g - GBrazo) * (1.f - FMath::Exp(-Dt / FMath::Max(0.02f, K.RetrasoBrazo)));
	const float Rebote = -K.Rebote * a * FMath::Cos(2.f * PI * (ph - 0.06f));
	const float Vaiven = K.Vaiven * a * sg * FMath::Sin(PI * ph);
	const float GiroP = K.GiroPelvis * g;
	const FVector EjeGiro = FVector::CrossProduct(Izq, Frente).GetSafeNormal();          // + = cadera izquierda hacia adelante
	const FVector Aire = Izq * (-sg);
	const FVector EjeCaida = FVector::CrossProduct(Up, Aire).GetSafeNormal();             // + = cae la cadera de la pierna en el aire
	const float CaidaP = K.CaidaPelvis * a * FMath::Sin(PI * ph);
	const FQuat QGiro(EjeGiro, FMath::DegreesToRadians(GiroP)), QCaida(EjeCaida, FMath::DegreesToRadians(CaidaP));
	{
		FTransform T = FotoPelvis;
		T.SetLocation(FotoPelvis.GetLocation() + Up * (0.3f * Rebote) + Izq * Vaiven);
		T.SetRotation((QGiro * QCaida * FotoPelvis.GetRotation()).GetNormalized());
		SetCS(IPelvis, T);
	}
	// torso: contrarrota (hombros opuestos a la cadera, menos que una marcha), leve inclinacion segun velocidad y arranque
	const FVector EjeAdel = FVector::CrossProduct(Up, Frente).GetSafeNormal();
	const float Incl = K.Inclina * a + 1.5f * FMath::Clamp(Rapidez / (130.f * Esc), 0.f, 1.2f) + FMath::Clamp(Acel / (100.f * Esc) * 1.4f, -2.f, 2.5f);
	RotCS(ISpine1, FQuat(EjeGiro, FMath::DegreesToRadians(-0.7f * GiroP)) * FQuat(EjeCaida, FMath::DegreesToRadians(-0.6f * CaidaP)) * FQuat(EjeAdel, FMath::DegreesToRadians(0.6f * Incl)));
	RotCS(ISpine2, FQuat(EjeGiro, FMath::DegreesToRadians(-0.7f * GiroP)) * FQuat(EjeCaida, FMath::DegreesToRadians(-0.4f * CaidaP)) * FQuat(EjeAdel, FMath::DegreesToRadians(0.4f * Incl + K.Encorvado * a)));
	// cabeza estable: el cuello compensa parte del giro de hombros y de la inclinacion
	RotCS(INeck, FQuat(EjeGiro, FMath::DegreesToRadians(0.4f * GiroP)) * FQuat(EjeAdel, FMath::DegreesToRadians(-0.5f * Incl - 0.6f * K.Encorvado * a)));

	// ---- brazos: desde la pose de pie, braceo opuesto a las piernas, con retraso, codo flojo y asimetria
	if (FotoBrazos.Num() == 8)
	{
		if (bFotoProv && WAndar > 0.5f)       // brazos de referencia provisorios: promedio del braceo original (queda neutro)
		{
			const float kb = 1.f - FMath::Exp(-Dt / 0.35f);
			for (int32 k = 0; k < 2; ++k)
			{
				const int32 Id[4] = { IClav[k], IBrazo[k], IAntebrazo[k], IMano[k] };
				for (int32 j = 0; j < 4; ++j) FotoBrazos[k * 4 + j] = TMezcla(FotoBrazos[k * 4 + j], Out[Id[j]], kb);
			}
		}
		for (int32 k = 0; k < 2; ++k)
		{
			G[IClav[k]] = FotoBrazos[k * 4 + 0]; G[IBrazo[k]] = FotoBrazos[k * 4 + 1]; G[IAntebrazo[k]] = FotoBrazos[k * 4 + 2]; G[IMano[k]] = FotoBrazos[k * 4 + 3];
		}
		CSAll(G, C);
		for (int32 k = 0; k < 2; ++k)
		{
			const float Amp = K.Brazos * a * (k == 0 ? K.AsimBrazo : 2.f - K.AsimBrazo);
			float Ang = (k == 0 ? -1.f : 1.f) * GBrazo * Amp;                                        // el brazo acompana a la pierna contraria
			if (Ang < 0.f) Ang *= 0.65f;                                                                // va mas adelante que atras
			const float Flex = K.Codo * a * (0.35f + 0.65f * FMath::Max(0.f, Ang) / FMath::Max(Amp, 1.f));
			RotCS(IBrazo[k], FQuat(Lado, FMath::DegreesToRadians(Ang)));
			RotCS(IAntebrazo[k], FQuat(Lado, FMath::DegreesToRadians(Flex)));
			RotCS(IMano[k], FQuat(Lado, FMath::DegreesToRadians(0.3f * Flex)));
		}
	}

	// ---- piernas: la pelvis baja lo justo para que ninguna rodilla quede trabada (sin saltos de rodilla)
	FVector TobC[2], DirC[2], LatC[2];
	for (int32 k = 0; k < 2; ++k)
	{
		TobC[k] = M.InverseTransformPosition(TobW[k]);
		DirC[k] = M.InverseTransformVectorNoScale(DirW[k]).GetSafeNormal();
		LatC[k] = M.InverseTransformVectorNoScale(LatW[k]).GetSafeNormal();
	}
	// altura de la pelvis segun la pierna de apoyo (pendulo invertido): la pierna que sostiene queda casi estirada
	// (rodilla ~15 grados), sube en el medio del apoyo y baja en el doble apoyo; nadie camina flexionado ni trabado
	{
		float Aj = 1e9f;
		for (int32 k = 0; k < 2; ++k)
		{
			if (!Pies[k].bApoyo) continue;
			const FVector H = C[IMuslo[k]].GetLocation();
			const float Lm = 0.99f * (L1[k] + L2[k]);
			const float dh = FMath::Min(float(FVector::Dist2D(TobC[k], H)), 0.9f * Lm);
			Aj = FMath::Min(Aj, (TobC[k].Z + FMath::Sqrt(Lm * Lm - dh * dh)) - H.Z);
		}
		if (Aj > 1e8f) Aj = 0.f;
		Aj = FMath::Clamp(Aj, -7.f, 7.f);
		Hundir = FMath::Lerp(Hundir, Aj, 1.f - FMath::Exp(-Dt / (Aj < Hundir ? 0.04f : 0.09f)));
		FTransform T = C[IPelvis]; T.AddToTranslation(Up * Hundir); SetCS(IPelvis, T);
	}
	for (int32 k = 0; k < 2; ++k)
	{
		const FVector H = C[IMuslo[k]].GetLocation();
		FVector d = TobC[k] - H;
		const float Lmax = L1[k] + L2[k];
		const float dist = FMath::Clamp(float(d.Size()), FMath::Abs(L1[k] - L2[k]) + 0.5f, 0.995f * Lmax);
		const FVector dn = d.GetSafeNormal();
		const float aa = (L1[k] * L1[k] - L2[k] * L2[k] + dist * dist) / (2.f * dist);
		const float hh = FMath::Sqrt(FMath::Max(0.f, L1[k] * L1[k] - aa * aa));
		FVector Polo = DirC[k]; Polo.Z = 0.f; Polo += Izq * (Sig(k) * 0.08f);                  // rodilla hacia donde apunta el pie
		FVector b = Polo - dn * FVector::DotProduct(Polo, dn);
		if (!b.Normalize()) b = Frente;
		const FVector Kn = H + dn * aa + b * hh, A2 = H + dn * dist;
		FVector n = FVector::CrossProduct(Kn - H, A2 - Kn);
		if (!n.Normalize()) n = -Lado;
		if (FVector::DotProduct(n, -Lado) < 0.f) n = -n;
		{ FTransform T = C[IMuslo[k]]; T.SetRotation(TBase2(EjeMuslo[k], BisagraMuslo[k], Kn - H, n)); SetCS(IMuslo[k], T); }
		{ FTransform T = C[IPant[k]]; T.SetRotation(TBase2(EjePant[k], BisagraPant[k], A2 - Kn, n)); SetCS(IPant[k], T); }
		{ FTransform T = C[IPie[k]]; T.SetRotation(TBase2(EjePie[k], LadoPie[k], DirC[k], LatC[k])); SetCS(IPie[k], T); }
		// dedos planos en el suelo cuando el talon se levanta
		if (ThPie[k] < 0.f && Despeg[k] > 0.f)
		{
			const FVector fC = FVector(DirC[k].X, DirC[k].Y, 0.f).GetSafeNormal();
			RotCS(IDedo[k], FQuat(FVector::CrossProduct(fC, Up).GetSafeNormal(), FMath::DegreesToRadians(-ThPie[k] * Despeg[k])));
		}
	}

	// ---- mezcla con la animacion de la secuencia segun el peso del andar
	const float w = TSuave(WAndar);
	TArray<int32> Huesos = { IPelvis, ISpine1, ISpine2, INeck };
	for (int32 k = 0; k < 2; ++k) { Huesos.Add(IMuslo[k]); Huesos.Add(IPant[k]); Huesos.Add(IPie[k]); Huesos.Add(IDedo[k]); Huesos.Add(IClav[k]); Huesos.Add(IBrazo[k]); Huesos.Add(IAntebrazo[k]); Huesos.Add(IMano[k]); }
	for (int32 i : Huesos) if (i != INDEX_NONE) Out[i] = TMezcla(Out[i], G[i], w);
}
