// SPDX-License-Identifier: MIT
	lighting.SkyColor = MAT_COLOR( g_SkyColor.rgb );
	lighting.GroundColor = MAT_COLOR( g_GroundColor.rgb );
	lighting.AmbientColor = MAT_COLOR( g_AmbientColor.rgb );
	lighting.NumPointLights = ( int )g_LightColor.w;
	for ( int index = 0; index < 4; ++index )
	{
		lighting.PointLightPositions[index] = g_PointLightPositions[index];
		lighting.PointLightColors[index] = float4( MAT_COLOR( g_PointLightColors[index].rgb ), g_PointLightColors[index].a );
	}
	lighting.Environment = g_Environment;
	return lighting;
}
