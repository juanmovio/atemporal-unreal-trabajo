#include "ATMFamHUD.h"
#include "Rendering/DrawElements.h"

using namespace ATMFam;

void SATMFamDeco::Construct(const FArguments& InArgs)
{
	Tipo = InArgs._Tipo; Variante = InArgs._Variante;
	Hover = InArgs._Hover; Pulso = InArgs._Pulso; Tiempo = InArgs._Tiempo;
	SetCanTick(false);
}

void SATMFamDeco::Circulo(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f C, float R, const FLinearColor& Col) const
{
	if (R <= 0.15f) return;
	Punto.OutlineSettings.CornerRadii = FVector4(R, R, R, R);
	Punto.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(2.f * R, 2.f * R), FSlateLayoutTransform(C - FVector2f(R, R))), &Punto, ESlateDrawEffect::None, Col);
}

void SATMFamDeco::Polilinea(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, const TArray<FVector2f>& P, float Grosor, const FLinearColor& Col) const
{
	FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), P, ESlateDrawEffect::None, Col, true, Grosor);
}

void SATMFamDeco::Semitono(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f Origen, FVector2f Area, float Paso, float RMax, float Crecer,
	const FLinearColor& Col, const FVector2f& Clip0, const FVector2f& Clip1) const
{
	// trama de puntos: crecen hacia la esquina inferior derecha (como la referencia)
	for (float y = Origen.Y; y <= Origen.Y + Area.Y; y += Paso)
	{
		const int32 Fila = FMath::RoundToInt((y - Origen.Y) / Paso);
		for (float x = Origen.X + ((Fila & 1) ? Paso * 0.5f : 0.f); x <= Origen.X + Area.X; x += Paso)
		{
			const float u = (x - Origen.X) / FMath::Max(1.f, Area.X), v = (y - Origen.Y) / FMath::Max(1.f, Area.Y);
			const float d = FMath::Clamp(0.85f * u + 0.55f * v - 0.35f, 0.f, 1.f);
			const float R = RMax * FMath::Pow(d, 1.25f) * (1.f + 0.25f * Crecer);
			if (R < 0.6f) continue;
			if (x - R < Clip0.X || y - R < Clip0.Y || x + R > Clip1.X || y + R > Clip1.Y) continue;
			Circulo(Out, Layer, G, FVector2f(x, y), R, Col);
		}
	}
}

int32 SATMFamDeco::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f S = FVector2f(G.GetLocalSize());
	const float H = Hover.Get(0.f), P = Pulso.Get(0.f), T = Tiempo.Get(0.f);
	const FLinearColor Ro = Rosa(), Cr = Crema();
	int32 L = LayerId;

	if (Tipo == EATMFamDeco::Globo)
	{
		const float Rad = 30.f, Borde = 4.5f;
		// halo rosa muy suave (sombra grafica)
		Halo2.OutlineSettings.CornerRadii = FVector4(Rad + 14.f, Rad + 14.f, Rad + 14.f, Rad + 14.f);
		Halo.OutlineSettings.CornerRadii = FVector4(Rad + 7.f, Rad + 7.f, Rad + 7.f, Rad + 7.f);
		FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(S + FVector2f(28.f, 28.f), FSlateLayoutTransform(FVector2f(-14.f, -8.f))), &Halo2, ESlateDrawEffect::None, Ro.CopyWithNewOpacity(0.06f));
		FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(S + FVector2f(14.f, 14.f), FSlateLayoutTransform(FVector2f(-7.f, -2.f))), &Halo, ESlateDrawEffect::None, Ro.CopyWithNewOpacity(0.10f));
		++L;
		// trazos sueltos (rulos) que salen del globo, como en la referencia
		{
			TArray<FVector2f> A, B;
			const FVector2f C1(S.X - 300.f, 4.f), C2(70.f, S.Y - 6.f);
			for (int32 i = 0; i <= 72; ++i)
			{
				const float a = 2.f * PI * i / 72.f;
				const float rx = 270.f, ry = 46.f, rot = FMath::DegreesToRadians(-9.f);
				const FVector2f e(rx * FMath::Cos(a), ry * FMath::Sin(a));
				A.Add(C1 + FVector2f(e.X * FMath::Cos(rot) - e.Y * FMath::Sin(rot), e.X * FMath::Sin(rot) + e.Y * FMath::Cos(rot)));
				const FVector2f f(64.f * FMath::Cos(a), 24.f * FMath::Sin(a));
				B.Add(C2 + FVector2f(f.X * FMath::Cos(0.35f) - f.Y * FMath::Sin(0.35f), f.X * FMath::Sin(0.35f) + f.Y * FMath::Cos(0.35f)));
			}
			Polilinea(Out, L, G, A, 2.4f, Ro.CopyWithNewOpacity(0.85f));
			Polilinea(Out, L, G, B, 2.2f, Ro.CopyWithNewOpacity(0.75f));
		}
		++L;
		// colita del globo (abajo a la izquierda)
		const float CS = 30.f; const FVector2f CC(96.f, S.Y - 2.f);
		Cola.TintColor = FSlateColor(Cr); Cola.OutlineSettings.Color = FSlateColor(Ro); Cola.OutlineSettings.Width = Borde;
		FSlateDrawElement::MakeRotatedBox(Out, L, G.ToPaintGeometry(FVector2f(CS, CS), FSlateLayoutTransform(CC - FVector2f(CS * 0.5f, CS * 0.5f))), &Cola, ESlateDrawEffect::None, FMath::DegreesToRadians(45.f));
		++L;
		// globo
		Caja.TintColor = FSlateColor(Cr); Caja.OutlineSettings.Color = FSlateColor(Ro); Caja.OutlineSettings.Width = Borde;
		Caja.OutlineSettings.CornerRadii = FVector4(Rad, Rad, Rad, Rad);
		FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(S, FSlateLayoutTransform()), &Caja, ESlateDrawEffect::None, FLinearColor::White);
		++L;
		// une la colita con el globo (tapa el borde en la union)
		Parche.TintColor = FSlateColor(Cr);
		const float Medio = CS * 0.70710678f - Borde * 1.35f;
		FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(FVector2f(2.f * Medio, Borde + 2.f), FSlateLayoutTransform(FVector2f(CC.X - Medio, S.Y - Borde - 1.f))), &Parche, ESlateDrawEffect::None, FLinearColor::White);
		// semitono rosa en el sector derecho
		const float AnchoSemi = FMath::Min(330.f, S.X * 0.28f);
		Semitono(Out, L, G, FVector2f(S.X - AnchoSemi, 10.f), FVector2f(AnchoSemi - 14.f, S.Y - 20.f), 15.f, 6.6f, 0.f, Ro,
			FVector2f(Borde + 4.f, Borde + 4.f), S - FVector2f(Borde + 4.f, Borde + 4.f));
		return L + 1;
	}

	// ---- opcion de respuesta
	const float Rad = 24.f;
	const float Borde = FMath::Lerp(3.f, 4.5f, H);
	if (H > 0.01f || P > 0.01f)
	{
		Halo.OutlineSettings.CornerRadii = FVector4(Rad + 6.f, Rad + 6.f, Rad + 6.f, Rad + 6.f);
		FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(S + FVector2f(12.f, 12.f), FSlateLayoutTransform(FVector2f(-6.f, 0.f))), &Halo, ESlateDrawEffect::None, Ro.CopyWithNewOpacity(0.20f * FMath::Max(H, P)));
	}
	++L;
	Caja.TintColor = FSlateColor(FMath::Lerp(Cr, RosaPalido(), FMath::Clamp(P * 0.9f + H * 0.18f, 0.f, 1.f)));
	Caja.OutlineSettings.Color = FSlateColor(FMath::Lerp(RosaSuave(), Ro, FMath::Clamp(0.55f + H, 0.f, 1.f)));
	Caja.OutlineSettings.Width = Borde;
	Caja.OutlineSettings.CornerRadii = FVector4(Rad, Rad, Rad, Rad);
	FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(S, FSlateLayoutTransform()), &Caja, ESlateDrawEffect::None, FLinearColor::White);
	++L;
	const float Mov = H * (0.5f + 0.5f * FMath::Sin(T * 2.6f));   // microanimacion solo con el cursor encima
	const FVector2f Clip0(Borde + 3.f, Borde + 3.f), Clip1 = S - FVector2f(Borde + 3.f, Borde + 3.f);
	switch (Variante % 3)
	{
	case 0:   // mancha organica que asoma por la derecha
	{
		const FVector2f C(S.X - 48.f - 6.f * H, S.Y * 0.5f - 2.f * Mov);
		const float k = 0.68f * (1.f + 0.06f * H) * FMath::Min(1.f, S.Y / 70.f);
		const FVector2f Lob[] = { {0, 0}, {-22, -16}, {16, -20}, {-14, 20}, {22, 12}, {-34, 2}, {6, 26}, {30, -4} };
		const float Rr[] = { 23.f, 14.f, 13.f, 12.f, 13.f, 9.f, 9.f, 10.f };
		for (int32 i = 0; i < 8; ++i) Circulo(Out, L, G, C + Lob[i] * k, Rr[i] * k, Ro);
		break;
	}
	case 1:   // dos trazos ondulados verticales
	{
		for (int32 w = 0; w < 2; ++w)
		{
			TArray<FVector2f> Pt;
			const float X0 = S.X - 92.f + 22.f * w;
			for (int32 i = 0; i <= 40; ++i)
			{
				const float y = Clip0.Y + (Clip1.Y - Clip0.Y) * i / 40.f;
				Pt.Add(FVector2f(X0 + 9.f * FMath::Sin(y * 0.075f + w * 0.9f + T * 2.2f * H), y));
			}
			Polilinea(Out, L, G, Pt, 2.3f, Ro.CopyWithNewOpacity(0.9f));
		}
		break;
	}
	default:  // semitono en la esquina
		Semitono(Out, L, G, FVector2f(S.X - 210.f, 8.f), FVector2f(196.f, S.Y - 14.f), 12.f, 5.2f, H, Ro, Clip0, Clip1);
		break;
	}
	return L + 1;
}
