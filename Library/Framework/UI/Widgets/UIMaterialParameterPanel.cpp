// SPDX-License-Identifier: MIT
#include "UIMaterialParameterPanel.h"

#include "Library/Framework/Material/Material.h"

namespace
{
	const FColor32 GroupColor( 150, 200, 255 );
	const FColor32 NameColor( 230, 234, 242 );
	constexpr float32 SliderHeight = 18.0f;
	constexpr float32 GroupGap = 6.0f;
}

CUIMaterialParameterPanel::CUIMaterialParameterPanel()
{
	SetOrientation( EUIOrientation::Vertical );
	SetSpacing( 2.0f );
}

FString CUIMaterialParameterPanel::MakeLabelText( const FString& Name, float32 Value )
{
	return FString::Printf( "%s  %.3g", *Name, static_cast<double>( Value ) );
}

int32 CUIMaterialParameterPanel::Build( const TSharedPtr<CMaterial>& InMaterial, const FUISliderStyle& SliderStyle, const TSharedPtr<CFont>& Font, float32 Width, const TArray<FString>& GroupOrder )
{
	RemoveAllChildren();
	Rows.Empty();
	Material = InMaterial;
	if ( !Material.IsValid() || !Material->IsValid() )
	{
		return 0;
	}
	const FMaterialProgram& Program = Material->GetProgram();
	// 見出しごとにまとめる（GroupOrder の順が先、そのあと最初に現れた順。見出しの無いものは、最後）
	TArray<const FMaterialParamSlot*> Ordered;
	TArray<FString> Groups;
	for ( const FString& Group : GroupOrder )
	{
		if ( !Groups.Contains( Group ) )
		{
			Groups.Add( Group );
		}
	}
	for ( const FMaterialParamSlot& Slot : Program.Params )
	{
		if ( !Slot.IsFromParameterCollection() && Slot.Type == EMaterialValueType::Float && Slot.HasRange() && !Groups.Contains( Slot.Group ) )
		{
			Groups.Add( Slot.Group );
		}
	}
	if ( Groups.Remove( FString() ) > 0 )
	{
		Groups.Add( FString() );
	}
	for ( const FString& Group : Groups )
	{
		for ( const FMaterialParamSlot& Slot : Program.Params )
		{
			if ( !Slot.IsFromParameterCollection() && Slot.Type == EMaterialValueType::Float && Slot.HasRange() && Slot.Group == Group )
			{
				Ordered.Add( &Slot );
			}
		}
	}
	FString CurrentGroup;
	bool bFirstGroup = true;
	for ( const FMaterialParamSlot* SlotPointer : Ordered )
	{
		const FMaterialParamSlot& Slot = *SlotPointer;
		// 見出しが変わるところに、見出しの行
		if ( !Slot.Group.IsEmpty() && Slot.Group != CurrentGroup )
		{
			TSharedPtr<CUILabel> Header = MakeShared<CUILabel>();
			Header->SetFont( Font );
			Header->SetText( Slot.Group );
			Header->SetColor( GroupColor );
			FUILayoutProperties HeaderLayout = Header->GetLayout();
			HeaderLayout.Margin.Top = bFirstGroup ? 0.0f : GroupGap;
			Header->SetLayout( HeaderLayout );
			AddChild( Header );
			CurrentGroup = Slot.Group;
			bFirstGroup = false;
		}
		float32 Value = Slot.Default.x;
		Material->GetScalar( Slot.Name, Value );
		FRow Row;
		Row.Name = Slot.Name;
		Row.Label = MakeShared<CUILabel>();
		Row.Label->SetFont( Font );
		Row.Label->SetColor( NameColor );
		Row.Label->SetText( MakeLabelText( Slot.Name, Value ) );
		Row.Label->SetTooltip( Slot.Description );
		Row.Slider = MakeShared<CUISlider>();
		Row.Slider->SetName( Slot.Name );
		Row.Slider->SetStyle( SliderStyle );
		Row.Slider->SetRange( Slot.Range.x, Slot.Range.y );
		Row.Slider->SetStep( ( Slot.Range.y - Slot.Range.x ) / 1000.0f ); // 範囲の 1/1000 の刻み（なめらかに動かせて、値の文字が長くならない）
		Row.Slider->SetValue( Value, false );
		Row.Slider->SetTooltip( Slot.Description );
		FUILayoutProperties SliderLayout = Row.Slider->GetLayout();
		SliderLayout.FixedWidth = Width;
		SliderLayout.FixedHeight = SliderHeight;
		SliderLayout.HorizontalAlignment = EUIAlignment::Start;
		Row.Slider->SetLayout( SliderLayout );
		// 動かすと、マテリアルの値と、行の文字を変える（部品は、このパネルが持つので、パネルより長く生きない）
		const FString Name = Slot.Name;
		CUILabel* Label = Row.Label.Get();
		CMaterial* Target = Material.Get();
		Row.Slider->OnValueChanged.Add( [Name, Label, Target]( CUIWidget&, float32 NewValue )
		{
			Target->SetScalar( Name, NewValue );
			Label->SetText( MakeLabelText( Name, NewValue ) );
		} );
		AddChild( Row.Label );
		AddChild( Row.Slider );
		Rows.Add( Row );
	}
	return Rows.Num();
}

CUISlider* CUIMaterialParameterPanel::FindSlider( const FString& Name ) const
{
	for ( const FRow& Row : Rows )
	{
		if ( Row.Name == Name )
		{
			return Row.Slider.Get();
		}
	}
	return nullptr;
}

void CUIMaterialParameterPanel::Refresh()
{
	if ( !Material.IsValid() )
	{
		return;
	}
	for ( FRow& Row : Rows )
	{
		float32 Value = 0.0f;
		if ( Material->GetScalar( Row.Name, Value ) )
		{
			Row.Slider->SetValue( Value, false );
			Row.Label->SetText( MakeLabelText( Row.Name, Value ) );
		}
	}
}
