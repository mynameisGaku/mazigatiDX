// SPDX-License-Identifier: MIT

SubstrateLighting MatLighting( float3 world, float3 normal )
{
	SubstrateLighting lighting;
	lighting.LightColor = MAT_COLOR( g_LightColor.rgb );
