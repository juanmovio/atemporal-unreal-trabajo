// ATEMPORAL - Familia: dibujo del HUD (globo de dialogo, etiqueta y opciones) con el lenguaje grafico de Atemporal:
// fondo crema, borde rosa, semitonos, trazos y manchas rosas. Todo vectorial (Slate), sin texturas.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"
#include "Brushes/SlateRoundedBoxBrush.h"

namespace ATMFam
{
	// paleta de FAMILIA (sRGB de la referencia)
	inline FLinearColor Rosa()       { return FLinearColor::FromSRGBColor(FColor(232, 30, 140)); }
	inline FLinearColor RosaSuave()  { return FLinearColor::FromSRGBColor(FColor(244, 120, 184)); }
	inline FLinearColor RosaPalido() { return FLinearColor::FromSRGBColor(FColor(252, 226, 239)); }
	inline FLinearColor Crema()      { return FLinearColor::FromSRGBColor(FColor(250, 240, 225)); }
	inline FLinearColor Tinta()      { return FLinearColor::FromSRGBColor(FColor(30, 27, 31)); }
}

enum class EATMFamDeco : uint8 { Globo, Opcion };

class ATEMPORAL_ENTREVISTA_API SATMFamDeco : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SATMFamDeco) : _Tipo(EATMFamDeco::Globo), _Variante(0), _Hover(0.f), _Pulso(0.f), _Tiempo(0.f) {}
		SLATE_ARGUMENT(EATMFamDeco, Tipo)
		SLATE_ARGUMENT(int32, Variante)          // opciones: 0 mancha, 1 ondas, 2 semitono
		SLATE_ATTRIBUTE(float, Hover)            // 0..1
		SLATE_ATTRIBUTE(float, Pulso)            // 0..1 (click)
		SLATE_ATTRIBUTE(float, Tiempo)           // segundos (microanimacion)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(16.f, 16.f); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void Circulo(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f C, float R, const FLinearColor& Col) const;
	void Polilinea(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, const TArray<FVector2f>& P, float Grosor, const FLinearColor& Col) const;
	void Semitono(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f Origen, FVector2f Area, float Paso, float RMax, float Crecer, const FLinearColor& Col, const FVector2f& Clip0, const FVector2f& Clip1) const;

	EATMFamDeco Tipo = EATMFamDeco::Globo;
	int32 Variante = 0;
	TAttribute<float> Hover, Pulso, Tiempo;
	mutable FSlateRoundedBoxBrush Caja = FSlateRoundedBoxBrush(FLinearColor::White, 28.f, FLinearColor::White, 4.f);
	mutable FSlateRoundedBoxBrush Halo = FSlateRoundedBoxBrush(FLinearColor::White, 34.f);
	mutable FSlateRoundedBoxBrush Halo2 = FSlateRoundedBoxBrush(FLinearColor::White, 40.f);
	mutable FSlateRoundedBoxBrush Cola = FSlateRoundedBoxBrush(FLinearColor::White, 4.f, FLinearColor::White, 4.f);
	mutable FSlateRoundedBoxBrush Punto = FSlateRoundedBoxBrush(FLinearColor::White, 8.f);
	mutable FSlateRoundedBoxBrush Parche = FSlateRoundedBoxBrush(FLinearColor::White, 0.f);
};
