// SPDX-License-Identifier: MIT

// The depth of the opaque scene seen from the camera, divided by far (0 = at the camera, 1 = at the far plane or nothing).
float4 main( VertexOutput i ) : SV_Target
{
	return float4( MatViewDepth( i.World ) / g_Time.z, 0.0, 0.0, 1.0 );
}
