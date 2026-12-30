// dynamesh_view: draws the mesh, like nav_edit without the editing.
// Reads the server's memory directly, so listen server host only. Kept in static meshes per block that only get rebuilt on changes.

#include "cbase.h"
#include "dynamesh/dynamesh_shared.h"
#include "igamesystem.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imesh.h"
#include "con_nprint.h"
#include "model_types.h"
#include "tier1/interface.h"
#include "tier1/fmtstr.h"
#include "KeyValues.h"
#include "view.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static ConVar dynamesh_view_distance( "dynamesh_view_distance", "0", FCVAR_NONE, "How far away dynamesh_view shows the bots' mesh. 0 shows all of it." );
static ConVar dynamesh_view_walls( "dynamesh_view_walls", "0", FCVAR_NONE, "Whether dynamesh_view shows faintly what's behind walls, as far as this. 0 doesn't." );
static ConVar dynamesh_view_text( "dynamesh_view_text", "1", FCVAR_NONE, "Whether dynamesh_view also shows what the colours mean, what the mesh costs and what's under the crosshair." );

static const int kSquaresPerPart = 2048;
static const int kHopsPerPart = 1024;
static const float kPartsTime = 0.0008f;	// rebuild budget per frame, secs
static const float kPartDelay = 0.1f;		// per block

static const float kLift = 2.0f;			// off the ground
static const float kGap = 0.75f;			// gap between squares
static const float kThickness = 0.8f;		// line width
static const float kPickDistance = 3000.0f;

static const unsigned char kFill = 45;		// fill alpha

static const color32 s_GroundColor[DYNA_GROUNDS] =
{
	{ 40, 220, 80, 255 },		// flat
	{ 60, 140, 255, 255 },		// slope
	{ 255, 220, 40, 255 },		// stairs
	{ 190, 90, 255, 255 },		// crouch
	{ 255, 30, 30, 255 },		// hurt
	{ 15, 50, 200, 255 },		// water
	{ 0, 170, 190, 255 },		// under water
};

static const char *s_pszGround[DYNA_GROUNDS] = { "flat", "slope", "stairs", "crouch", "hurts", "water", "under water" };

static const color32 s_WayColor[DYNA_WAYS] =
{
	{ 255, 255, 255, 220 },
	{ 255, 140, 20, 230 },		// jump
	{ 255, 60, 150, 230 },		// crouch jump
	{ 60, 230, 230, 140 },		// drop
	{ 255, 255, 255, 230 },		// ladder
	{ 170, 110, 60, 255 },		// door
	{ 150, 255, 170, 230 },		// wind
	{ 190, 255, 40, 230 },		// swim
};

static const char *s_pszWay[DYNA_WAYS] = { "walk", "jump", "jump, legs up", "drop", "ladder", "door", "wind", "swim" };

static const color32 s_RouteColor = { 255, 255, 255, 255 };

class C_DynameshDrawing : public C_BaseEntity
{
public:
	DECLARE_CLASS( C_DynameshDrawing, C_BaseEntity );

	virtual bool	ShouldDraw( void )			{ return true; }
	virtual bool	IsTransparent( void )		{ return true; }
	virtual bool	ShouldReceiveProjectedTextures( int flags )	{ return false; }
	virtual ShadowType_t ShadowCastType( void )	{ return SHADOWS_NONE; }
	virtual int		DrawModel( int flags );
	virtual void	GetRenderBounds( Vector &vecMins, Vector &vecMaxs )
	{
		vecMins.Init( -MAX_COORD_INTEGER, -MAX_COORD_INTEGER, -MAX_COORD_INTEGER );
		vecMaxs.Init( MAX_COORD_INTEGER, MAX_COORD_INTEGER, MAX_COORD_INTEGER );
	}
};

class CDynameshViewer : public CAutoGameSystemPerFrame
{
public:
	CDynameshViewer();

	virtual void	Update( float flFrameTime );
	virtual void	LevelShutdownPreEntity( void )	{ PutAway(); }
	virtual void	Shutdown( void );

	void			Toggle( void );
	void			Draw( void );
	void			ForgetParts( void );

private:
	struct Part_t
	{
		int				iBlock;
		unsigned int	nStamp;
		float			flWritten;
		bool			bSeen;
		IMesh			*pFill;
		IMesh			*pLines;
		Vector			vecMins, vecMaxs;
	};

	void			PutAway( void );
	bool			GetReady( void );
	void			WritePart( Part_t &part );
	void			FreePart( Part_t &part );
	void			LookAhead( void );
	void			ShowText( void );
	void			DrawParts( bool bFill, float flFar );
	void			DrawRoutes( IMatRenderContext *pRenderContext );
	void			DrawPick( IMatRenderContext *pRenderContext );

	IDynameshView			*m_pView;
	C_DynameshDrawing		*m_pDrawing;
	CMaterialReference		m_Material;
	CMaterialReference		m_BehindMaterial;
	CUtlVector< Part_t >	m_Parts;
	short					m_iPartOf[DYNAMESH_MAX_BLOCKS];
	DynaViewPick_t			m_Pick;
	bool					m_bPicked;
	bool					m_bOn;
	bool					m_bHooked;
};

static CDynameshViewer s_Viewer;

// video mode change frees them
static void Dynamesh_ReleaseBuffers( void )
{
	s_Viewer.ForgetParts();
}

int C_DynameshDrawing::DrawModel( int flags )
{
	if ( !( flags & STUDIO_RENDER ) || ( flags & ( STUDIO_SHADOWDEPTHTEXTURE | STUDIO_SSAODEPTHTEXTURE ) ) )
		return 0;
	s_Viewer.Draw();
	return 1;
}

CDynameshViewer::CDynameshViewer() : CAutoGameSystemPerFrame( "CDynameshViewer" )
{
	m_pView = NULL;
	m_pDrawing = NULL;
	m_bPicked = m_bOn = m_bHooked = false;
	memset( m_iPartOf, -1, sizeof( m_iPartOf ) );
}

void CDynameshViewer::Toggle( void )
{
	m_bOn = !m_bOn;
	if ( !m_bOn )
	{
		PutAway();
		Msg( "dynamesh_view off\n" );
		return;
	}

	// only works when hosting
	if ( !m_pView )
	{
#ifdef _WIN32
		CreateInterfaceFn pFactory = Sys_GetFactory( "server.dll" );
#else
		CreateInterfaceFn pFactory = Sys_GetFactory( "server" DLL_EXT_STRING );
#endif
		m_pView = pFactory ? (IDynameshView *)pFactory( DYNAMESH_VIEW_INTERFACE, NULL ) : NULL;
	}
	if ( !m_pView )
	{
		Msg( "dynamesh_view only works for whoever hosts the game\n" );
		m_bOn = false;
		return;
	}
	Msg( m_pView->BlockCount() ? "dynamesh_view on\n" : "dynamesh_view on; it shows once there's a bot in the map\n" );
}

void CDynameshViewer::FreePart( Part_t &part )
{
	CMatRenderContextPtr pRenderContext( materials );
	if ( part.pFill )
		pRenderContext->DestroyStaticMesh( part.pFill );
	if ( part.pLines )
		pRenderContext->DestroyStaticMesh( part.pLines );
	part.pFill = part.pLines = NULL;
}

void CDynameshViewer::ForgetParts( void )
{
	for ( int i = 0; i < m_Parts.Count(); i++ )
		FreePart( m_Parts[i] );
	m_Parts.Purge();
	memset( m_iPartOf, -1, sizeof( m_iPartOf ) );
}

void CDynameshViewer::PutAway( void )
{
	ForgetParts();
	m_bPicked = false;
	if ( m_pDrawing )
	{
		m_pDrawing->Release();
		m_pDrawing = NULL;
	}
}

void CDynameshViewer::Shutdown( void )
{
	PutAway();
	m_Material.Shutdown();
	m_BehindMaterial.Shutdown();
	if ( m_bHooked )
		materials->RemoveReleaseFunc( Dynamesh_ReleaseBuffers );
	m_bHooked = false;
}

// made in code, so no vmt needed
static void Dynamesh_MakeMaterial( CMaterialReference &material, const char *pszName, bool bBehind )
{
	KeyValues *pKeys = new KeyValues( "UnlitGeneric" );
	pKeys->SetString( "$basetexture", "vgui/white" );
	pKeys->SetInt( "$vertexcolor", 1 );
	pKeys->SetInt( "$vertexalpha", 1 );
	pKeys->SetInt( "$translucent", 1 );
	pKeys->SetInt( "$nocull", 1 );
	pKeys->SetInt( "$nofog", 1 );
	if ( bBehind )
	{
		pKeys->SetInt( "$ignorez", 1 );
		pKeys->SetFloat( "$alpha", 0.15f );
	}
	material.Init( pszName, pKeys );
}

bool CDynameshViewer::GetReady( void )
{
	if ( !m_Material.IsValid() )
	{
		Dynamesh_MakeMaterial( m_Material, "__dynamesh_view", false );
		Dynamesh_MakeMaterial( m_BehindMaterial, "__dynamesh_view_behind", true );
	}
	if ( !m_bHooked )
	{
		materials->AddReleaseFunc( Dynamesh_ReleaseBuffers );
		m_bHooked = true;
	}
	if ( !m_pDrawing )
	{
		m_pDrawing = new C_DynameshDrawing;
		if ( !m_pDrawing->InitializeAsClientEntity( NULL, RENDER_GROUP_TRANSLUCENT_ENTITY ) )
		{
			m_pDrawing->Release();
			m_pDrawing = NULL;
			return false;
		}
	}
	return true;
}

void CDynameshViewer::Update( float flFrameTime )
{
	if ( !m_bOn || !engine->IsInGame() )
		return;

	const int nBlocks = m_pView->BlockCount();
	if ( !nBlocks )
	{
		PutAway();
		if ( dynamesh_view_text.GetBool() )
			engine->Con_NPrintf( 2, "dynamesh: none, there are no bots" );
		return;
	}
	if ( !GetReady() )
		return;

	for ( int i = 0; i < m_Parts.Count(); i++ )
		m_Parts[i].bSeen = false;

	const double flUntil = Plat_FloatTime() + kPartsTime;
	bool bTime = true;
	const float flFar = dynamesh_view_distance.GetFloat() > 0.0f ? dynamesh_view_distance.GetFloat() + 512.0f : FLT_MAX;
	for ( int i = 0; i < nBlocks; i++ )
	{
		DynaViewBlock_t block;
		if ( !m_pView->GetBlock( i, block ) || !block.m_nSquares )
			continue;

		const Vector2D vecNearest( clamp( MainViewOrigin().x, block.m_vecMins.x, block.m_vecMaxs.x ), clamp( MainViewOrigin().y, block.m_vecMins.y, block.m_vecMaxs.y ) );
		if ( ( vecNearest - MainViewOrigin().AsVector2D() ).Length() > flFar )
			continue;

		if ( m_iPartOf[block.m_iBlock] < 0 )
		{
			m_iPartOf[block.m_iBlock] = m_Parts.AddToTail();
			Part_t &part = m_Parts.Tail();
			memset( &part, 0, sizeof( part ) );
			part.iBlock = block.m_iBlock;
			part.nStamp = block.m_nStamp - 1;
			part.flWritten = -1.0f;
		}

		Part_t &part = m_Parts[m_iPartOf[block.m_iBlock]];
		part.bSeen = true;
		if ( part.nStamp == block.m_nStamp || !bTime || gpGlobals->realtime - part.flWritten < kPartDelay )
			continue;

		part.nStamp = block.m_nStamp;
		part.flWritten = gpGlobals->realtime;
		WritePart( part );
		bTime = ( Plat_FloatTime() < flUntil );
	}

	for ( int i = m_Parts.Count() - 1; i >= 0; i-- )
	{
		if ( m_Parts[i].bSeen )
			continue;
		FreePart( m_Parts[i] );
		m_iPartOf[m_Parts[i].iBlock] = -1;
		m_Parts.FastRemove( i );
		if ( i < m_Parts.Count() )
			m_iPartOf[m_Parts[i].iBlock] = i;
	}

	LookAhead();
	if ( dynamesh_view_text.GetBool() )
		ShowText();
}

void CDynameshViewer::LookAhead( void )
{
	Vector vecForward;
	AngleVectors( MainViewAngles(), &vecForward );
	trace_t tr;
	UTIL_TraceLine( MainViewOrigin(), MainViewOrigin() + vecForward * kPickDistance, MASK_SOLID, C_BasePlayer::GetLocalPlayer(), COLLISION_GROUP_NONE, &tr );
	m_bPicked = tr.DidHit() && m_pView->Pick( tr.endpos, m_Pick );
}

static void Dynamesh_Corner( CMeshBuilder &builder, const Vector &vecAt, const color32 &color )
{
	builder.Position3fv( vecAt.Base() );
	builder.Normal3f( 0.0f, 0.0f, 1.0f );
	builder.Color4ub( color.r, color.g, color.b, color.a );
	builder.TexCoord2f( 0, 0.5f, 0.5f );
	builder.AdvanceVertex();
}

static void Dynamesh_Quad( CMeshBuilder &builder, int &nVertex, const Vector *pCorners, const color32 &color )
{
	for ( int i = 0; i < 4; i++ )
		Dynamesh_Corner( builder, pCorners[i], color );

	static const int s_nOrder[6] = { 0, 1, 2, 0, 2, 3 };
	for ( int i = 0; i < 6; i++ )
	{
		builder.Index( nVertex + s_nOrder[i] );
		builder.AdvanceIndex();
	}
	nVertex += 4;
}

static void Dynamesh_Line( CMeshBuilder &builder, int &nVertex, const Vector &vecFrom, const Vector &vecTo, float flThickness, const color32 &color )
{
	Vector vecAlong = vecTo - vecFrom, vecRight, vecUp;
	if ( VectorNormalize( vecAlong ) < 0.1f )
		vecAlong.Init( 0, 0, 1 );
	VectorVectors( vecAlong, vecRight, vecUp );
	for ( int i = 0; i < 2; i++ )
	{
		const Vector vecSide = ( i ? vecUp : vecRight ) * flThickness;
		const Vector vecCorner[4] = { vecFrom - vecSide, vecFrom + vecSide, vecTo + vecSide, vecTo - vecSide };
		Dynamesh_Quad( builder, nVertex, vecCorner, color );
	}
}

// up, across, down
static const int kQuadsPerHop = 7;
static void Dynamesh_Hop( CMeshBuilder &builder, int &nVertex, const DynaViewHop_t &hop, float flThickness )
{
	const color32 &color = s_WayColor[hop.m_nWay];
	const Vector vecLift( 0, 0, kLift + 0.5f );

	Vector vecMark[4];
	for ( int j = 0; j < 4; j++ )
		vecMark[j] = hop.m_vecPoint[0] + vecLift + Vector( ( j == 1 || j == 2 ) ? 5.0f : -5.0f, j >= 2 ? 5.0f : -5.0f, 0 );
	Dynamesh_Quad( builder, nVertex, vecMark, color );

	for ( int j = 0; j < 3; j++ )
		Dynamesh_Line( builder, nVertex, hop.m_vecPoint[j] + vecLift, hop.m_vecPoint[j + 1] + vecLift, hop.m_nWay == DYNA_DROP ? flThickness * 0.5f : flThickness, color );
}

static void Dynamesh_Corners( const DynaViewSquare_t &square, float flLift, Vector *pCorners )
{
	const Vector vecMiddle = ( square.m_vecCorner[0] + square.m_vecCorner[1] + square.m_vecCorner[2] + square.m_vecCorner[3] ) * 0.25f;
	for ( int j = 0; j < 4; j++ )
		pCorners[j] = square.m_vecCorner[j] + ( vecMiddle - square.m_vecCorner[j] ) * ( kGap / ( DYNAMESH_SQUARE_SIZE * 0.5f ) ) + Vector( 0, 0, flLift );
}

void CDynameshViewer::WritePart( Part_t &part )
{
	static DynaViewSquare_t s_Squares[kSquaresPerPart];
	static DynaViewHop_t s_Hops[kHopsPerPart];

	FreePart( part );
	const int nSquares = m_pView->GetSquares( part.iBlock, s_Squares, kSquaresPerPart );
	const int nHops = m_pView->GetHops( part.iBlock, s_Hops, kHopsPerPart );
	if ( !nSquares )
		return;

	// the shader draws nothing if a component is missing
	const VertexFormat_t nFormat = VERTEX_POSITION | VERTEX_NORMAL | VERTEX_COLOR | VERTEX_TEXCOORD_SIZE( 0, 2 ) | VERTEX_USERDATA_SIZE( 4 );
	CMatRenderContextPtr pRenderContext( materials );
	part.pFill = pRenderContext->CreateStaticMesh( nFormat, TEXTURE_GROUP_OTHER, m_Material );
	part.pLines = pRenderContext->CreateStaticMesh( nFormat, TEXTURE_GROUP_OTHER, m_Material );
	if ( !part.pFill || !part.pLines )
	{
		FreePart( part );
		return;
	}

	ClearBounds( part.vecMins, part.vecMaxs );
	Vector vecCorner[4];
	{
		const int nQuads = nSquares + nHops * kQuadsPerHop;
		CMeshBuilder builder;
		builder.Begin( part.pFill, MATERIAL_TRIANGLES, nQuads * 4, nQuads * 6 );
		int nVertex = 0;
		for ( int i = 0; i < nSquares; i++ )
		{
			color32 color = s_GroundColor[s_Squares[i].m_nGround];
			color.a = kFill;
			Dynamesh_Corners( s_Squares[i], kLift, vecCorner );
			Dynamesh_Quad( builder, nVertex, vecCorner, color );
			for ( int j = 0; j < 4; j++ )
				AddPointToBounds( vecCorner[j], part.vecMins, part.vecMaxs );
		}
		for ( int i = 0; i < nHops; i++ )
		{
			Dynamesh_Hop( builder, nVertex, s_Hops[i], kThickness );
			for ( int j = 0; j < 4; j++ )
				AddPointToBounds( s_Hops[i].m_vecPoint[j], part.vecMins, part.vecMaxs );
		}
		builder.End();
	}
	{
		CMeshBuilder builder;
		builder.Begin( part.pLines, MATERIAL_LINES, nSquares * 4, nSquares * 8 );
		for ( int i = 0; i < nSquares; i++ )
		{
			Dynamesh_Corners( s_Squares[i], kLift + 0.25f, vecCorner );
			for ( int j = 0; j < 4; j++ )
				Dynamesh_Corner( builder, vecCorner[j], s_GroundColor[s_Squares[i].m_nGround] );
			for ( int j = 0; j < 4; j++ )
			{
				builder.Index( i * 4 + j );
				builder.AdvanceIndex();
				builder.Index( i * 4 + ( ( j + 1 ) & 3 ) );
				builder.AdvanceIndex();
			}
		}
		builder.End();
	}
}

void CDynameshViewer::DrawParts( bool bFill, float flFar )
{
	for ( int i = 0; i < m_Parts.Count(); i++ )
	{
		const Part_t &part = m_Parts[i];
		if ( !part.pFill || engine->CullBox( part.vecMins, part.vecMaxs ) )
			continue;
		if ( flFar > 0.0f && CalcDistanceToAABB( part.vecMins, part.vecMaxs, CurrentViewOrigin() ) > flFar )
			continue;
		if ( bFill )
			part.pFill->Draw();
		part.pLines->Draw();
	}
}

void CDynameshViewer::Draw( void )
{
	if ( !m_bOn || !m_pView || !m_Material.IsValid() )
		return;

	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PushMatrix();
	pRenderContext->LoadIdentity();

	if ( dynamesh_view_walls.GetFloat() > 0.0f )
	{
		pRenderContext->Bind( m_BehindMaterial );
		DrawParts( false, dynamesh_view_walls.GetFloat() );
	}
	pRenderContext->Bind( m_Material );
	DrawParts( true, dynamesh_view_distance.GetFloat() );
	DrawPick( pRenderContext );
	DrawRoutes( pRenderContext );

	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PopMatrix();
}

void CDynameshViewer::DrawPick( IMatRenderContext *pRenderContext )
{
	if ( !m_bPicked )
		return;

	const int nQuads = 1 + 8 + m_Pick.m_nNext * 2 + m_Pick.m_nHops * kQuadsPerHop;
	IMesh *pMesh = pRenderContext->GetDynamicMesh( true, NULL, NULL, m_Material );
	CMeshBuilder builder;
	builder.Begin( pMesh, MATERIAL_TRIANGLES, nQuads * 4, nQuads * 6 );
	int nVertex = 0;

	color32 color = s_GroundColor[m_Pick.m_Square.m_nGround];
	Vector vecCorner[4];
	Dynamesh_Corners( m_Pick.m_Square, kLift + 0.75f, vecCorner );
	color.a = 140;
	Dynamesh_Quad( builder, nVertex, vecCorner, color );
	for ( int i = 0; i < 4; i++ )
		Dynamesh_Line( builder, nVertex, vecCorner[i], vecCorner[( i + 1 ) & 3], 0.6f, s_RouteColor );

	const Vector vecLift( 0, 0, kLift + 1.5f );
	for ( int i = 0; i < m_Pick.m_nNext; i++ )
		Dynamesh_Line( builder, nVertex, m_Pick.m_vecPos + vecLift, m_Pick.m_vecNext[i] + vecLift, 0.6f, s_RouteColor );
	for ( int i = 0; i < m_Pick.m_nHops; i++ )
		Dynamesh_Hop( builder, nVertex, m_Pick.m_Hop[i], kThickness * 2.0f );
	builder.End();
	pMesh->Draw();
}

void CDynameshViewer::DrawRoutes( IMatRenderContext *pRenderContext )
{
	const int nRoutes = m_pView->RouteCount();
	for ( int i = 0; i < nRoutes; i++ )
	{
		static Vector s_Points[256];
		const int nPoints = m_pView->GetRoute( i, s_Points, ARRAYSIZE( s_Points ) );
		if ( nPoints < 2 )
			continue;

		IMesh *pMesh = pRenderContext->GetDynamicMesh( true, NULL, NULL, m_Material );
		CMeshBuilder builder;
		builder.Begin( pMesh, MATERIAL_TRIANGLES, ( nPoints - 1 ) * 8, ( nPoints - 1 ) * 12 );
		int nVertex = 0;
		const Vector vecLift( 0, 0, 6.0f );
		for ( int j = 1; j < nPoints; j++ )
			Dynamesh_Line( builder, nVertex, s_Points[j - 1] + vecLift, s_Points[j] + vecLift, 1.5f, s_RouteColor );
		builder.End();
		pMesh->Draw();
	}
}

static void Dynamesh_Print( int nLine, const color32 &color, const char *pszText )
{
	con_nprint_t line;
	line.index = nLine;
	line.time_to_live = 0.2f;
	line.fixed_width_font = false;
	line.color[0] = color.r / 255.0f;
	line.color[1] = color.g / 255.0f;
	line.color[2] = color.b / 255.0f;
	engine->Con_NXPrintf( &line, "%s", pszText );
}

void CDynameshViewer::ShowText( void )
{
	DynaStats_t stats;
	m_pView->GetStats( stats );

	int nLine = 2;
	Dynamesh_Print( nLine++, s_RouteColor, CFmtStr( "dynamesh: %d squares, %d jumps, %d drops, %d KB%s", stats.m_nSquares,
		stats.m_nHops[DYNA_JUMP] + stats.m_nHops[DYNA_DUCKJUMP], stats.m_nHops[DYNA_DROP], stats.m_nBytes / 1024, stats.m_bScanning ? ", scanning" : "" ) );
	Dynamesh_Print( nLine++, s_RouteColor, CFmtStr( "%.3f ms a tick, %.2f at worst, %d waiting, %d routes at %.2f ms", stats.m_flAverage, stats.m_flWorst, stats.m_nWaiting, stats.m_nRoutes, stats.m_flRouteCost ) );
	for ( int i = 0; i < DYNA_GROUNDS; i++ )
		Dynamesh_Print( nLine++, s_GroundColor[i], s_pszGround[i] );
	for ( int i = DYNA_JUMP; i < DYNA_WAYS; i++ )
		Dynamesh_Print( nLine++, s_WayColor[i], s_pszWay[i] );
	Dynamesh_Print( nLine++, s_RouteColor, "thick white: a bot's route" );

	nLine++;
	if ( !m_bPicked )
		return;
	Dynamesh_Print( nLine++, s_GroundColor[m_Pick.m_Square.m_nGround], CFmtStr( "square %d: %s%s%s, %d ways to %s on", m_Pick.m_iSquare, s_pszGround[m_Pick.m_Square.m_nGround],
		m_Pick.m_bNoAir ? ", no air" : "", m_Pick.m_nTrouble ? ", bots have trouble here" : "", m_Pick.m_nNext, m_Pick.m_bSwims ? "swim" : "walk" ) );
	for ( int i = 0; i < m_Pick.m_nHops && i < 6; i++ )
	{
		const DynaViewHop_t &hop = m_Pick.m_Hop[i];
		const float flHigh = ( hop.m_nWay == DYNA_JUMP || hop.m_nWay == DYNA_DUCKJUMP ) ? hop.m_vecPoint[1].z - hop.m_vecPoint[0].z - 4.0f : fabsf( hop.m_vecPoint[3].z - hop.m_vecPoint[0].z );
		Dynamesh_Print( nLine++, s_WayColor[hop.m_nWay], CFmtStr( "%s, %.0f high, %.0f far", s_pszWay[hop.m_nWay], flHigh, ( hop.m_vecPoint[3] - hop.m_vecPoint[0] ).Length2D() ) );
	}
	if ( m_Pick.m_nHopsIn )
		Dynamesh_Print( nLine++, s_RouteColor, CFmtStr( "%d jumps, drops, ladders or doors end here", m_Pick.m_nHopsIn ) );
}

CON_COMMAND( dynamesh_view, "Shows what the bots see of the map, or stops showing it." )
{
	s_Viewer.Toggle();
}
