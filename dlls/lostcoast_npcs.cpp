/*
lostcoast_npcs.cpp - Half-Life 2: Lost Coast characters for the GameCube port

The Lost Coast bake (lostcoast-gc tools/bake_lostcoast_studio.py) turns the
map's npc_seagull / npc_fisherman / npc_combine_s into these entities, with
their Source models converted to GoldSrc studio files. Behaviour follows
Valve's own NPC code (Source SDK 2013 npc_crow.cpp for the gulls), cut down
to what the map asks of each character, and runs on a plain 0.1 s think:
no schedules, node graph or squad code, so it stays cheap on Gekko.

Only Lost Coast's stub BSP spawns these classnames.
*/

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "animation.h"
#include "weapons.h"	// bullet types and spreads (monster_lc_soldier)

// npc_crow.h
#define CROW_TAKEOFF_SPEED	170.0f
#define CROW_AIRSPEED		220.0f
// seagull.mdl Takeoff: AE_CROW_TAKEOFF at cycle 0.373
#define CROW_TAKEOFF_CYCLE	0.373f

// Probe switch: a line in the disc's gamecube.cfg (the GameCube boot file
// only forwards the switches the engine knows, so read it here).
static BOOL LC_BootSwitch( const char *word )
{
	int len = 0;
	char *d = (char *)LOAD_FILE_FOR_ME( (char *)"gamecube.cfg", &len );
	BOOL found = FALSE;

	if( !d )
		return FALSE;
	for( char *p = d; p < d + len; )
	{
		char *eol = p;
		size_t wl = strlen( word );

		while( eol < d + len && *eol != '\n' )
			eol++;
		if((size_t)( eol - p ) >= wl && !strncmp( p, word, wl ) && ( eol - p == (int)wl || p[wl] == '\r' || p[wl] == ' ' ))
			found = TRUE;
		p = eol + 1;
	}
	FREE_FILE( d );
	return found;
}

static float LC_Clamp( float v, float lo, float hi )
{
	return v < lo ? lo : ( v > hi ? hi : v );
}

//=========================================================
// monster_lc_seagull: npc_seagull (CNPC_Crow with the gull
// model). The map fires FlyAway,<path_corner> at spawn on two
// of its four gulls; they take off and circle the path loop
// for the rest of the level, alternating Fly and Soar.
//=========================================================
class CLCSeagull : public CBaseAnimating
{
public:
	void Spawn( void );
	void Precache( void );
	void EXPORT GullThink( void );

private:
	enum { GULL_SIT, GULL_TAKEOFF, GULL_FLY };

	void SetSeq( const char *label, BOOL restart );
	void ChooseFlySeq( void );
	void MoveFly( float interval );
	CBaseEntity *Goal( void );

	int	m_state;
	float	m_flLast;
	float	m_flSoarTime;
	BOOL	m_bSoar;
	BOOL	m_bLaunched;
	Vector	m_vFwd;
	Vector	m_vCurrentTarget;
	Vector	m_vDesiredTarget;
	string_t m_iGoal;
};

LINK_ENTITY_TO_CLASS( monster_lc_seagull, CLCSeagull )

void CLCSeagull::Precache( void )
{
	PRECACHE_MODEL( STRING( pev->model ));
}

void CLCSeagull::Spawn( void )
{
	Precache();
	SET_MODEL( ENT( pev ), STRING( pev->model ));
	UTIL_SetSize( pev, Vector( -8, -8, 0 ), Vector( 8, 8, 16 ));
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	pev->takedamage = DAMAGE_NO;
	m_state = GULL_SIT;
	m_iGoal = pev->target; // FlyAway target fired by the map at spawn
	UTIL_MakeVectors( pev->angles );
	m_vFwd = gpGlobals->v_forward;
	m_vCurrentTarget = m_vFwd;
	m_vDesiredTarget = g_vecZero;
	SetSeq( "idle", TRUE );
	pev->frame = RANDOM_FLOAT( 0, 255 );
	SetThink( &CLCSeagull::GullThink );
	pev->nextthink = gpGlobals->time + 0.1f + RANDOM_FLOAT( 0.0f, 0.2f );
	m_flLast = gpGlobals->time;
}

void CLCSeagull::SetSeq( const char *label, BOOL restart )
{
	int seq = LookupSequence( label );

	if( seq < 0 || ( seq == pev->sequence && !restart ))
		return;
	pev->sequence = seq;
	pev->frame = 0;
	pev->framerate = 1.0f;
	ResetSequenceInfo();
}

CBaseEntity *CLCSeagull::Goal( void )
{
	if( FStringNull( m_iGoal ))
		return NULL;
	return UTIL_FindEntityByTargetname( NULL, STRING( m_iGoal ));
}

// NPC_TranslateActivity for ACT_FLY: soar half the time while descending.
void CLCSeagull::ChooseFlySeq( void )
{
	if( m_flSoarTime < gpGlobals->time )
	{
		if( RANDOM_LONG( 0, 100 ) <= 50 && !m_bSoar && pev->velocity.z < 0 )
		{
			m_bSoar = TRUE;
			m_flSoarTime = gpGlobals->time + RANDOM_FLOAT( 1, 4 );
		}
		else
		{
			m_bSoar = FALSE;
			m_flSoarTime = gpGlobals->time + RANDOM_FLOAT( 3, 5 );
		}
	}
	SetSeq( m_bSoar ? "soar" : "fly", FALSE );
}

// CNPC_Crow::MoveCrowFly, flying a path_corner chain.
void CLCSeagull::MoveFly( float interval )
{
	CBaseEntity *goal = Goal();
	Vector vecMoveGoal, vecMoveDir, vecRight;
	float flDistance, flLerpMod, flRoll;

	if( interval > 1.0f )
		interval = 1.0f;
	if( !goal )
	{
		pev->velocity = g_vecZero;
		return;
	}
	vecMoveGoal = goal->pev->origin;
	vecMoveDir = vecMoveGoal - pev->origin;
	flDistance = vecMoveDir.Length();

	if( vecMoveGoal != m_vDesiredTarget )
		m_vDesiredTarget = vecMoveGoal;
	else
		m_vCurrentTarget = ( m_vDesiredTarget - pev->origin ).Normalize();

	flLerpMod = 0.25f;
	if( flDistance <= 256.0f )
		flLerpMod = 1.0f - ( flDistance / 256.0f );
	m_vFwd = m_vFwd + ( m_vCurrentTarget - m_vFwd ) * flLerpMod;

	// Reached the corner: on to the next one (the gull loops never end).
	if( flDistance < CROW_AIRSPEED * interval && !FStringNull( goal->pev->target ))
		m_iGoal = goal->pev->target;

	m_vFwd = m_vFwd.Normalize();
	pev->velocity = m_vFwd * CROW_AIRSPEED;

	// Bank into the turn (Source: dot(right, unnormalised move dir) * 45).
	pev->angles = UTIL_VecToAngles( m_vFwd );
	{
		Vector a = pev->angles;

		a.z = 0;
		UTIL_MakeVectors( a );
	}
	vecRight = gpGlobals->v_right;
	flRoll = LC_Clamp( DotProduct( vecRight, vecMoveDir ) * 45.0f, -45.0f, 45.0f );
	pev->angles.z = flRoll;
}

void CLCSeagull::GullThink( void )
{
	float interval = gpGlobals->time - m_flLast;

	m_flLast = gpGlobals->time;
	StudioFrameAdvance();
	pev->nextthink = gpGlobals->time + 0.1f;

	switch( m_state )
	{
	case GULL_SIT:
	{
		CBaseEntity *goal = Goal();
		TraceResult tr;

		if( !goal )
			return; // no FlyAway for this one: it stays put
		// InputFlyAway: only if the target is in sight.
		UTIL_TraceLine( pev->origin + Vector( 0, 0, 8 ), goal->pev->origin, ignore_monsters, ENT( pev ), &tr );
		if( tr.flFraction != 1.0f )
		{
			m_iGoal = 0;
			return;
		}
		m_state = GULL_TAKEOFF;
		m_bLaunched = FALSE;
		SetSeq( "takeoff", TRUE );
		pev->angles.y = UTIL_VecToYaw( goal->pev->origin - pev->origin );
		break;
	}
	case GULL_TAKEOFF:
	{
		CBaseEntity *goal = Goal();

		// Takeoff(): leave the ground straight at the goal on the event.
		if( !m_bLaunched && pev->frame >= CROW_TAKEOFF_CYCLE * 255.0f && goal )
		{
			Vector dir = ( goal->pev->origin - pev->origin ).Normalize();

			m_bLaunched = TRUE;
			pev->movetype = MOVETYPE_NOCLIP;
			pev->origin.z += 1.0f;
			UTIL_SetOrigin( pev, pev->origin );
			m_vFwd = dir;
			m_vCurrentTarget = dir;
			pev->angles = UTIL_VecToAngles( dir );
			pev->velocity = dir * CROW_TAKEOFF_SPEED;
		}
		if( m_fSequenceFinished )
		{
			m_state = GULL_FLY;
			m_bSoar = FALSE;
			m_flSoarTime = gpGlobals->time + RANDOM_FLOAT( 2, 5 );
			pev->movetype = MOVETYPE_NOCLIP;
			SetSeq( "fly", TRUE );
			pev->frame = RANDOM_FLOAT( 0.0f, 0.75f ) * 255.0f; // OnChangeActivity
		}
		break;
	}
	case GULL_FLY:
		MoveFly( interval );
		{
			static int logs;
			static float next;

			if( logs < 6 && gpGlobals->time >= next )
			{
				logs++;
				next = gpGlobals->time + 10.0f;
				ALERT( at_console, "Lost Coast: seagull %d flying %s at %.0f %.0f %.0f seq=%d\n",
					ENTINDEX( ENT( pev )), STRING( m_iGoal ), pev->origin.x, pev->origin.y,
					pev->origin.z, pev->sequence );
			}
		}
		if( m_fSequenceFinished )
		{
			m_fSequenceFinished = FALSE;
			ChooseFlySeq();
		}
		break;
	}
}

//=========================================================
// monster_lc_fisherman: npc_fisherman. The map's own logic,
// baked by lostcoast-gc tools/bake_lostcoast_actors.py:
//  - waits on the jetty until the player walks into the
//    trigger that starts lcs_fisherman_intro
//  - plays that scene from its .vcd timeline: speak, lookat,
//    face, moveto (gestures are listed; layered gestures wait
//    for engine support)
//  - then ai_goal_lead lead_to_gate: walks Source's AI node
//    graph (A*) to the gate marker, waits when the player falls
//    behind LeadDistance, comes back for him (Retrieve) and
//    plays the talker's LeadComingBack / LeadRetrieve scenes
//  - looks at the player through Source's head/spine/body
//    pose parameters, baked as GoldSrc bone controllers 0..3
//=========================================================
#define LC_MAX_EVENTS	40	// in one scene
// (the map has 21 scenes of 109 events: static data is heap on the GameCube,
// and the engine spawns no actor at all once less than 8 KB of it is left)
#define LC_EVENT_POOL	128	// in all of them (with his two cliff shouts, 115)
#define LC_MAX_SCENES	24	// intro, keys and every scene of the talker's concepts
#define LC_MAX_NODES	448	// the map has 438 (the route search keeps 11 bytes a node)
#define LC_MAX_LINKS	4096
#define LC_MAX_ROUTE	64
// How long a voice line takes from EMIT_SOUND to the speaker on the
// GameCube: the disc stream opens the file and reads its header on the next
// two mixes, and the mixer paints ahead of the DMA (measured in Dolphin,
// 73 to 194 ms, typically 140). Source starts a scene's speak events early
// by its own sound latency (CChoreoScene::SetSoundFileStartupLatency) so the
// line is heard at its time in the scene; so do we.
#define LC_SPEAK_LEAD	0.14f
#define LC_MAX_CUES	4	// the map's other triggers of his scenes (2: the cliff shouts)

enum { LCE_SPEAK, LCE_LOOKAT, LCE_FACE, LCE_MOVETO, LCE_GESTURE, LCE_FLEX, LCE_SEQUENCE, LCE_HINGE, LCE_BODY };

typedef struct
{
	char	type;
	char	started;
	unsigned char	ntags;	// gesture: timing tags, (event, sequence) fractions * 255
	unsigned char	tags[8];
	float	t0, t1;
	float	a, b;		// speak: volume, attenuation; moveto: distance
	// speak: the wave; gesture: the sequence. In the engine's string pool:
	// eight scenes of forty events with the name inline were 27 KB of the
	// GameCube's last free memory, and the intro stopped loading.
	const char	*arg;
} lc_event_t;

typedef struct
{
	const char	*file;	// in the engine's string pool
	int		n;
	float		end;
	lc_event_t	*ev;	// in g_lcEvents
} lc_scene_t;

// A trigger_once or trigger_look of the map that starts one of his scenes
// and nothing else (lc_cueN from the bake): the box, and for a look
// trigger the target the player has to look at, the cosine he must look
// within, for how long, and how long after he walks in it gives up.
typedef struct
{
	float		box[6];
	float		look[3], fov, looktime, timeout;
	float		touched, looked;
	string_t	scene;
	BOOL		pending, done;
} lc_cue_t;

// A trigger_once box, or a trigger_look (box + look target), from the bake:
// sets c->pending once it fires. TRUE when a look trigger has timed out
// (Source fires OnTimeout then, which this map connects to nothing).
static BOOL LC_CueWatch( lc_cue_t *c, CBaseEntity *pl )
{
	float now = gpGlobals->time;
	const Vector &o = pl->pev->origin;
	BOOL in = o.x >= c->box[0] && o.y >= c->box[1] && o.z >= c->box[2] - 36
		&& o.x <= c->box[3] && o.y <= c->box[4] && o.z <= c->box[5] + 36;

	if( !in )
		c->touched = c->looked = 0.0f;
	else if( c->fov <= 0.0f )
		c->pending = TRUE;
	else
	{
		Vector eye = o + pl->pev->view_ofs;
		Vector d = ( Vector( c->look[0], c->look[1], c->look[2] ) - eye ).Normalize();

		if( c->touched == 0.0f )
			c->touched = now;
		if( c->timeout > 0 && now - c->touched > c->timeout )
		{
			c->done = TRUE; // OnTimeout
			ALERT( at_console, "Lost Coast: look trigger at %.0f %.0f %.0f timed out\n", c->look[0], c->look[1], c->look[2] );
			return TRUE;
		}
		UTIL_MakeVectors( pl->pev->v_angle );
		if( DotProduct( d, gpGlobals->v_forward ) < c->fov )
			c->looked = 0.0f;
		else if( c->looked == 0.0f )
			c->looked = now;
		else if( now - c->looked >= c->looktime )
			c->pending = TRUE;
	}
	return FALSE;
}

static int LC_ParseCue( lc_cue_t *c, const char *v, char *scene, int scene_max )
{
	float *b = c->box;
	char fmt[96];

	memset( c, 0, sizeof( *c ));
	if( scene )
		snprintf( fmt, sizeof( fmt ), "%%f %%f %%f %%f %%f %%f %%%ds %%f %%f %%f %%f %%f %%f", scene_max - 1 );
	int n = scene ? sscanf( v, fmt, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], scene,
			&c->look[0], &c->look[1], &c->look[2], &c->fov, &c->looktime, &c->timeout ) - 1
		: sscanf( v, "%f %f %f %f %f %f %f %f %f %f %f %f", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5],
			&c->look[0], &c->look[1], &c->look[2], &c->fov, &c->looktime, &c->timeout );
	if( n == 6 )
		c->fov = 0.0f; // a plain trigger_once
	return n == 6 || n == 12;
}


// One fisherman per map: keep the bulky data out of entity private memory.
static lc_scene_t	g_lcScenes[LC_MAX_SCENES];
// The scenes share one run of events: forty to each scene was 13 KB for the
// hundred or so the map uses, and with ten scenes the 8 KB node graph file
// no longer found room on the GameCube heap (he walked in straight lines).
static lc_event_t	g_lcEvents[LC_EVENT_POOL];
static int		g_lcNumEvents;
static int		g_lcNumScenes;
// The node graph has no memory of its own. On the GameCube its file lives
// in ARAM (the heap does not have 8 KB in one piece when he spawns, and
// static arrays come out of the same heap), and a route is worked out on a
// copy read back onto the stack. Elsewhere the loaded file is used in place.
// The file's floats and shorts are big-endian, the console's own order;
// other hosts swap in place.
#define LC_GRAPH_MAX	8192	// bytes of file
static int		g_lcNumNodes, g_lcNumLinks;
static float		(*g_lcNodes)[3];
static unsigned short	(*g_lcLinks)[2];
static unsigned int	g_lcGraphAram;
static int		g_lcGraphLen;
extern "C" unsigned int GC_GameFileToAram( const char *path, int *len ) __attribute__(( weak ));
extern "C" void GC_GameAramRead( unsigned int aram, void *dst, int bytes ) __attribute__(( weak ));

// buf: LC_GRAPH_MAX + 32 bytes, 32-byte aligned.
static void LC_GraphOpen( byte *buf )
{
	if( g_lcGraphAram && GC_GameAramRead )
	{
		GC_GameAramRead( g_lcGraphAram, buf, g_lcGraphLen );
		g_lcNodes = (float (*)[3])( buf + 8 );
		g_lcLinks = (unsigned short (*)[2])( buf + 8 + g_lcNumNodes * 12 );
	}
}

static float LC_Approach( float target, float value, float speed )
{
	float d = target - value;

	if( d > speed )
		return value + speed;
	if( d < -speed )
		return value - speed;
	return target;
}

// His text files (scenes, the talker) are read onto the stack on the
// GameCube: the engine's file loader wants each whole from the heap, which
// has no two kilobytes in one piece left when he spawns (the intro scene
// stopped loading). Elsewhere they load the usual way.
#define LC_TEXT_MAX	4096
extern "C" int GC_GameFileRead( const char *path, void *dst, int max ) __attribute__(( weak ));

static char *LC_ReadText( const char *file, char *buf, int *len )
{
	if( GC_GameFileRead )
	{
		*len = GC_GameFileRead( file, buf, LC_TEXT_MAX );
		return *len > 0 ? buf : NULL;
	}
	return (char *)LOAD_FILE_FOR_ME( (char *)file, len );
}

static void LC_FreeText( char *d, const char *buf )
{
	if( d && d != buf )
		FREE_FILE( d );
}

static lc_scene_t *LC_LoadScene( const char *file )
{
	int i, len = 0;
	char *data, *p, line[160], text[LC_TEXT_MAX];
	lc_scene_t *sc;

	for( i = 0; i < g_lcNumScenes; i++ )
		if( !strcmp( g_lcScenes[i].file, file ))
			return &g_lcScenes[i];
	if( g_lcNumScenes >= LC_MAX_SCENES )
		return NULL;
	data = LC_ReadText( file, text, &len );
	if( !data )
	{
		ALERT( at_console, "Lost Coast: scene %s missing\n", file );
		return NULL;
	}
	sc = &g_lcScenes[g_lcNumScenes++];
	memset( sc, 0, sizeof( *sc ));
	sc->file = STRING( ALLOC_STRING( file ));
	sc->ev = &g_lcEvents[g_lcNumEvents];
	for( p = data; p < data + len; )
	{
		char kind[16], arg[64];
		float t0 = 0, t1 = 0, a = 0, b = 0;
		int n = 0;
		lc_event_t *ev;

		while( p < data + len && ( *p == '\n' || *p == '\r' ))
			p++;
		while( p < data + len && *p != '\n' && *p != '\r' && n < (int)sizeof( line ) - 1 )
			line[n++] = *p++;
		while( p < data + len && *p != '\n' )
			p++;
		line[n] = 0;
		if( !n || line[0] == '/' )
			continue;
		arg[0] = 0;
		if( sscanf( line, "%15s", kind ) != 1 )
			continue;
		if( !strcmp( kind, "end" ))
		{
			sscanf( line, "%*s %f", &sc->end );
			continue;
		}
		if( sc->n >= LC_MAX_EVENTS || g_lcNumEvents >= LC_EVENT_POOL )
			continue;
		ev = &sc->ev[sc->n];
		memset( ev, 0, sizeof( *ev ));
		if( !strcmp( kind, "speak" ) && sscanf( line, "%*s %f %f %63s %f %f", &t0, &t1, arg, &a, &b ) >= 3 )
			ev->type = LCE_SPEAK;
		else if( !strcmp( kind, "lookat" ) && sscanf( line, "%*s %f %f %63s", &t0, &t1, arg ) >= 2 )
			ev->type = LCE_LOOKAT;
		else if( !strcmp( kind, "face" ) && sscanf( line, "%*s %f %f %63s", &t0, &t1, arg ) >= 2 )
			ev->type = LCE_FACE;
		else if( !strcmp( kind, "moveto" ) && sscanf( line, "%*s %f %f %63s %f", &t0, &t1, arg, &a ) >= 3 )
			ev->type = LCE_MOVETO;
		else if( !strcmp( kind, "flex" ) && sscanf( line, "%*s %f %f %63s", &t0, &t1, arg ) >= 3 )
			ev->type = LCE_FLEX; // the scene's facial track (brows, eyelids): a baked file
		else if( !strcmp( kind, "sequence" ) && sscanf( line, "%*s %f %f %63s", &t0, &t1, arg ) >= 3 )
			ev->type = LCE_SEQUENCE; // a whole-body animation: "seq_Name" or "seq_Name>seq_PostIdle:seconds"
		else if( !strcmp( kind, "hinge" ) && sscanf( line, "%*s %f %f %63s", &t0, &t1, arg ) >= 3 )
			ev->type = LCE_HINGE; // a hinged prop pushed open: "@x,y,z,degrees a second,stop angle"
		else if( !strcmp( kind, "body" ) && sscanf( line, "%*s %f %f %f", &t0, &t1, &a ) >= 3 )
			ev->type = LCE_BODY; // what he carries leaves his hand (the model's equipment batches)
		else if( !strcmp( kind, "gesture" ))
		{
			float tg[8];
			int got = sscanf( line, "%*s %f %f %63s %f %f %f %f %f %f %f %f", &t0, &t1, arg,
				&tg[0], &tg[1], &tg[2], &tg[3], &tg[4], &tg[5], &tg[6], &tg[7] );

			if( got < 3 )
				continue;
			ev->type = LCE_GESTURE;
			ev->ntags = ( got - 3 ) / 2;
			for( int k = 0; k < ev->ntags * 2; k++ )
				ev->tags[k] = (unsigned char)( LC_Clamp( tg[k], 0.0f, 1.0f ) * 255.0f + 0.5f );
		}
		else
			continue;
		ev->t0 = t0;
		ev->t1 = t1;
		ev->a = a;
		ev->b = b;
		// (a moveto keeps its target when it is a place, "@x,y,z,yaw"; "!player" needs none)
		ev->arg = ( ev->type == LCE_SPEAK || ev->type == LCE_GESTURE || ev->type == LCE_FLEX || ev->type == LCE_SEQUENCE || ev->type == LCE_HINGE
			|| ( ev->type == LCE_MOVETO && arg[0] == '@' )) ? STRING( ALLOC_STRING( arg )) : "";
		sc->n++;
		g_lcNumEvents++;
		if( ev->type == LCE_SPEAK )
			PRECACHE_SOUND( (char *)ev->arg );
	}
	LC_FreeText( data, text );
	return sc;
}

static void LC_LoadNodes( const char *file )
{
	int len = 0, i;
	byte *d;

	if( g_lcNumNodes )
		return;
	if( GC_GameFileToAram && GC_GameAramRead )
	{
		byte head[32] __attribute__(( aligned( 32 )));

		g_lcGraphAram = GC_GameFileToAram( file, &g_lcGraphLen );
		if( g_lcGraphAram && g_lcGraphLen >= 8 && g_lcGraphLen <= LC_GRAPH_MAX )
		{
			GC_GameAramRead( g_lcGraphAram, head, 8 );
			if( !memcmp( head, "LCNG", 4 ))
			{
				int nn = ( head[4] << 8 ) | head[5], nl = ( head[6] << 8 ) | head[7];

				if( nn <= LC_MAX_NODES && nl <= LC_MAX_LINKS && 8 + nn * 12 + nl * 4 <= g_lcGraphLen )
				{
					g_lcNumNodes = nn;
					g_lcNumLinks = nl;
				}
			}
		}
		if( !g_lcNumNodes )
			g_lcGraphAram = 0;
		ALERT( at_console, "Lost Coast: AI node graph %s: %d nodes, %d links (in ARAM)\n", file, g_lcNumNodes, g_lcNumLinks );
		return;
	}
	d = LOAD_FILE_FOR_ME( (char *)file, &len );
	if( !d )
		return;
	if( len >= 8 && !memcmp( d, "LCNG", 4 ) && !((size_t)d & 3 ))
	{
		int nn = ( d[4] << 8 ) | d[5], nl = ( d[6] << 8 ) | d[7];

		if( nn <= LC_MAX_NODES && nl <= LC_MAX_LINKS && 8 + nn * 12 + nl * 4 <= len )
		{
			const unsigned short one = 1;
			byte *p = d + 8;

			if( *(const byte *)&one ) // a little-endian host
			{
				for( i = 0; i < nn * 3; i++, p += 4 )
				{
					byte t0 = p[0], t1 = p[1];

					p[0] = p[3]; p[1] = p[2]; p[2] = t1; p[3] = t0;
				}
				for( i = 0; i < nl * 2; i++, p += 2 )
				{
					byte t0 = p[0];

					p[0] = p[1]; p[1] = t0;
				}
			}
			g_lcNodes = (float (*)[3])( d + 8 );
			g_lcLinks = (unsigned short (*)[2])( d + 8 + nn * 12 );
			for( i = 0; i < nl; i++ )
			{
				// a link to a node that is not there goes nowhere
				if( g_lcLinks[i][0] >= nn || g_lcLinks[i][1] >= nn )
					g_lcLinks[i][0] = g_lcLinks[i][1] = 0;
			}
			g_lcNumNodes = nn;
			g_lcNumLinks = nl;
			d = NULL; // kept for the level
		}
	}
	if( d )
		FREE_FILE( d );
	ALERT( at_console, "Lost Coast: AI node graph %s: %d nodes, %d links\n", file, g_lcNumNodes, g_lcNumLinks );
}

static int LC_NearestNode( const Vector &p )
{
	int best = -1;
	float bd = 1e30f;

	for( int i = 0; i < g_lcNumNodes; i++ )
	{
		Vector d( g_lcNodes[i][0] - p.x, g_lcNodes[i][1] - p.y, ( g_lcNodes[i][2] - p.z ) * 2.0f );
		float l = d.Length();

		if( l < bd )
		{
			bd = l;
			best = i;
		}
	}
	return best;
}

// A* over the node graph (CAI_Pathfinder's job). Returns waypoint count.
static int LC_Route( const Vector &from, const Vector &to, Vector *out, int maxout )
{
	// (on the stack, like the graph: static data is heap on the GameCube,
	// and five kilobytes of it kept the map's actors from spawning)
	float g[LC_MAX_NODES], f[LC_MAX_NODES];
	short prev[LC_MAX_NODES];
	char state[LC_MAX_NODES]; // 0 new, 1 open, 2 closed
	byte graph[LC_GRAPH_MAX + 32] __attribute__(( aligned( 32 )));
	int s, e, i, n = 0;
	short path[LC_MAX_NODES];

	LC_GraphOpen( graph );
	if( !g_lcNodes )
		return 0;
	s = LC_NearestNode( from );
	e = LC_NearestNode( to );

	if( s < 0 || e < 0 )
		return 0;
	for( i = 0; i < g_lcNumNodes; i++ )
	{
		g[i] = 1e30f;
		prev[i] = -1;
		state[i] = 0;
	}
	g[s] = 0;
	f[s] = ( Vector( g_lcNodes[s] ) - Vector( g_lcNodes[e] )).Length();
	state[s] = 1;
	for( ;; )
	{
		int cur = -1;
		float bf = 1e30f;

		for( i = 0; i < g_lcNumNodes; i++ )
			if( state[i] == 1 && f[i] < bf )
			{
				bf = f[i];
				cur = i;
			}
		if( cur < 0 || cur == e )
			break;
		state[cur] = 2;
		for( i = 0; i < g_lcNumLinks; i++ )
		{
			int o;
			float c;

			if( g_lcLinks[i][0] >= g_lcNumNodes || g_lcLinks[i][1] >= g_lcNumNodes )
				continue; // a link to a node that is not there
			if( g_lcLinks[i][0] == cur )
				o = g_lcLinks[i][1];
			else if( g_lcLinks[i][1] == cur )
				o = g_lcLinks[i][0];
			else
				continue;
			if( state[o] == 2 )
				continue;
			c = g[cur] + ( Vector( g_lcNodes[cur] ) - Vector( g_lcNodes[o] )).Length();
			if( c < g[o] )
			{
				g[o] = c;
				prev[o] = cur;
				f[o] = c + ( Vector( g_lcNodes[o] ) - Vector( g_lcNodes[e] )).Length();
				state[o] = 1;
			}
		}
	}
	if( prev[e] < 0 && e != s )
		return 0;
	for( i = e; i >= 0 && n < LC_MAX_NODES; i = prev[i] )
		path[n++] = i;
	{
		int k = 0;

		for( i = n - 1; i >= 0 && k < maxout - 1; i-- )
			out[k++] = Vector( g_lcNodes[path[i]] );
		out[k++] = to;
		return k;
	}
}

class CLCFisherman : public CBaseAnimating
{
public:
	void Spawn( void );
	void Precache( void );
	void KeyValue( KeyValueData *pkvd );
	void EXPORT FishThink( void );

private:
	enum { FS_WAIT, FS_SCENE, FS_LEAD, FS_DONE };

	void SetSeq( const char *label );
	CBaseEntity *Player( void );
	Vector PlayerPos( void );
	void StartScene( lc_scene_t *sc );
	void PlayGesture( lc_event_t *ev, float sceneStart );
	void PlaySequence( lc_event_t *ev, float sceneStart );
	void RunScene( float interval );
	void RunLead( float interval );
	BOOL WalkTo( const Vector &goal, float interval, float stopdist, BOOL follow_z = TRUE );
	void UpdateLook( float interval );
	void FaceYaw( float yaw, float interval );
	void Concept( const char *concept );

	int		m_state;
	// The scene the map starts when the player reaches the gate (his keys,
	// opening it, sitting down), and the trigger volume that starts it.
	float		m_gate[6];
	BOOL		m_bHaveGate, m_bGateDone;
	// The map's nag once the gate is open: a trigger that turns an
	// env_speaker on while the player stands in it. m_nagDelay: seconds
	// after the gate scene, the speaker's shortest and longest gap, the
	// trigger's wait.
	float		m_nag[6], m_nagDelay[4];
	BOOL		m_bHaveNag;
	string_t	m_iszNagConcept;
	float		m_flNagFrom, m_flNagNext, m_flNagTouch;
	string_t	m_iszGateScene;
	// A whole-body sequence in flight: he stands where he is until it ends.
	// m_pszPost: the idle that takes over and loops when it does.
	float		m_flSeqEnd, m_flPostLen;
	float		m_flGateTest;	// -lcgatetest: when the probe starts the gate scene
	const char	*m_pszPost;
	float		m_flLast;
	lc_scene_t	*m_pScene;
	float		m_flSceneStart;
	BOOL		m_bLook, m_bFace, m_bMoving;
	float		m_look[4];	// current pose values: head yaw, head pitch, spine yaw, body yaw
	float		m_lookRange[4][4];
	int		m_nLook;
	float		m_trigger[6];
	BOOL		m_bHaveTrigger;
	string_t	m_iszScene, m_iszNodes, m_iszTalker;
	Vector		m_vLeadGoal;
	float		m_flLeadYaw, m_flLeadDist, m_flRetrieveDist;
	BOOL		m_bHaveLead, m_bRetrieving, m_bWaiting;
	Vector		m_route[LC_MAX_ROUTE];
	int		m_nRoute, m_iRoute;
	float		m_flNextTalk;
	float		m_flTest;
	lc_cue_t	m_cue[LC_MAX_CUES];
	int		m_nCues, m_iCueLook;	// m_iCueLook: the cue a probe's player stands in
	float		m_flCueTest;		// -lcgatetest: when the probe fires the next cue
	void RunCues( CBaseEntity *pl );
};

LINK_ENTITY_TO_CLASS( monster_lc_fisherman, CLCFisherman )

// A box that stands where a shut gate leaf does. The props are the
// renderer's and have no collision; the leaf's box comes with its 'hinge'
// event, and the box goes when the leaf swings.
class CLCBlocker : public CBaseEntity
{
public:
	void Spawn( void ) { pev->solid = SOLID_BBOX; pev->movetype = MOVETYPE_NONE; pev->effects |= EF_NODRAW; }
	int ObjectCaps( void ) { return FCAP_DONT_SAVE; }
};
LINK_ENTITY_TO_CLASS( lc_blocker, CLCBlocker )

static void LC_BlockerTrace( const char *when, const float *b, edict_t *skip )
{
	// across the leaf, through the thin way, at standing height
	Vector a( ( b[0] + b[3] ) * 0.5f, ( b[1] + b[4] ) * 0.5f, b[2] + 60.0f ), c = a;
	TraceResult tr;
	int k = ( b[3] - b[0] < b[4] - b[1] ) ? 0 : 1;

	a[k] -= 64.0f;
	c[k] += 64.0f;
	UTIL_TraceHull( a, c, dont_ignore_monsters, human_hull, skip, &tr );
	ALERT( at_console, "Lost Coast: gate leaf %s: a player gets %d%% of the way through (start %d all %d hit %s)\n", when,
		(int)( tr.flFraction * 100.0f ), tr.fStartSolid, tr.fAllSolid, tr.pHit ? STRING( tr.pHit->v.classname ) : "-" );
}

void CLCFisherman::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "lc_trigger" ))
	{
		m_bHaveTrigger = sscanf( pkvd->szValue, "%f %f %f %f %f %f", &m_trigger[0], &m_trigger[1],
			&m_trigger[2], &m_trigger[3], &m_trigger[4], &m_trigger[5] ) == 6;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_nag_trigger" ))
	{
		m_bHaveNag = sscanf( pkvd->szValue, "%f %f %f %f %f %f", &m_nag[0], &m_nag[1],
			&m_nag[2], &m_nag[3], &m_nag[4], &m_nag[5] ) == 6;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_nag_concept" ))
	{
		m_iszNagConcept = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_nag_delay" ))
	{
		sscanf( pkvd->szValue, "%f %f %f %f", &m_nagDelay[0], &m_nagDelay[1], &m_nagDelay[2], &m_nagDelay[3] );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_gate_trigger" ))
	{
		m_bHaveGate = sscanf( pkvd->szValue, "%f %f %f %f %f %f", &m_gate[0], &m_gate[1],
			&m_gate[2], &m_gate[3], &m_gate[4], &m_gate[5] ) == 6;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_gate_scene" ))
	{
		m_iszGateScene = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_scene" ))
	{
		m_iszScene = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( !strncmp( pkvd->szKeyName, "lc_cue", 6 ) && m_nCues < LC_MAX_CUES )
	{
		lc_cue_t *c = &m_cue[m_nCues];
		char scene[96];

		if( LC_ParseCue( c, pkvd->szValue, scene, sizeof( scene )))
		{
			c->scene = ALLOC_STRING( scene );
			m_nCues++;
		}
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_nodes" ))
	{
		m_iszNodes = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_talker" ))
	{
		m_iszTalker = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_lead_goal" ))
	{
		m_bHaveLead = sscanf( pkvd->szValue, "%f %f %f %f", &m_vLeadGoal.x, &m_vLeadGoal.y,
			&m_vLeadGoal.z, &m_flLeadYaw ) == 4;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_lead_dist" ))
	{
		m_flLeadDist = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_retrieve_dist" ))
	{
		m_flRetrieveDist = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_look" ))
	{
		float *r = &m_lookRange[0][0];

		m_nLook = sscanf( pkvd->szValue, "%f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f",
			r, r + 1, r + 2, r + 3, r + 4, r + 5, r + 6, r + 7, r + 8, r + 9, r + 10, r + 11,
			r + 12, r + 13, r + 14, r + 15 ) / 4;
		pkvd->fHandled = TRUE;
	}
	else
		CBaseAnimating::KeyValue( pkvd );
}

void CLCFisherman::Precache( void )
{
	// The node graph before anything else of his: its file is 8 KB in one
	// piece and stays loaded, and the GameCube heap only has that much in
	// one piece before his model and scenes have taken theirs (without it
	// he walked every route in a straight line).
	if( !FStringNull( m_iszNodes ))
		LC_LoadNodes( STRING( m_iszNodes ));
	PRECACHE_MODEL( STRING( pev->model ));
	if( !FStringNull( m_iszScene ))
		LC_LoadScene( STRING( m_iszScene ));
	if( !FStringNull( m_iszGateScene ))
		LC_LoadScene( STRING( m_iszGateScene ));
	for( int i = 0; i < m_nCues; i++ )
		LC_LoadScene( STRING( m_cue[i].scene ));
	if( !FStringNull( m_iszTalker ))
	{
		int len = 0;
		char text[LC_TEXT_MAX];
		char *d = LC_ReadText( STRING( m_iszTalker ), text, &len );

		if( d )
		{
			// "<Concept> scene scene ..." lines: preload the lead concepts.
			char *p = d, word[64];
			int n;

			while( p < d + len && sscanf( p, "%63s%n", word, &n ) == 1 )
			{
				p += n;
				if( word[0] == '/' )
				{
					while( p < d + len && *p != '\n' )
						p++; // comment line
					continue;
				}
				if( strstr( word, "scripts/lc/" ))
					LC_LoadScene( word );
			}
			LC_FreeText( d, text );
		}
	}
}

void CLCFisherman::Spawn( void )
{
	Precache();
	// The leaves his gate scene will swing stand shut until then.
	if( !FStringNull( m_iszGateScene ))
	{
		lc_scene_t *sc = LC_LoadScene( STRING( m_iszGateScene ));

		for( int i = 0; sc && i < sc->n; i++ )
		{
			float pv[3], speed, stop, b[6];
			lc_event_t *ev = &sc->ev[i];

			if( ev->type != LCE_HINGE || ev->a > 0 || sscanf( ev->arg, "@%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f", &pv[0], &pv[1], &pv[2],
				&speed, &stop, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5] ) != 11 )
				continue;
			CLCBlocker *bl = GetClassPtr( (CLCBlocker *)NULL );

			bl->pev->classname = MAKE_STRING( "lc_blocker" );
			bl->Spawn();
			UTIL_SetOrigin( bl->pev, Vector(( b[0] + b[3] ) * 0.5f, ( b[1] + b[4] ) * 0.5f, b[2] ));
			UTIL_SetSize( bl->pev, Vector(( b[0] - b[3] ) * 0.5f, ( b[1] - b[4] ) * 0.5f, 0 ),
				Vector(( b[3] - b[0] ) * 0.5f, ( b[4] - b[1] ) * 0.5f, b[5] - b[2] ));
			ev->a = (float)ENTINDEX( bl->edict());
		}
	}
	SET_MODEL( ENT( pev ), STRING( pev->model ));
	UTIL_SetSize( pev, Vector( -13, -13, 0 ), Vector( 13, 13, 72 ));
	pev->solid = SOLID_BBOX;
	pev->movetype = MOVETYPE_STEP;
	pev->flags |= FL_MONSTER | FL_FLY; // kinematic: walks the node graph, no gravity
	pev->takedamage = DAMAGE_NO;
	pev->yaw_speed = 90;
	m_state = FS_WAIT;
	if( m_flLeadDist <= 0 )
		m_flLeadDist = 128;
	if( m_flRetrieveDist <= 0 )
		m_flRetrieveDist = 96;
	if( !FStringNull( m_iszNodes ))
		LC_LoadNodes( STRING( m_iszNodes ));
	// The map spawns him already on "idle", so SetSeq would see no change
	// and leave the frame rate at zero: he stood frozen on frame 0.
	pev->sequence = LookupSequence( "idle" );
	if( pev->sequence < 0 )
		pev->sequence = 0;
	pev->frame = 0;
	pev->framerate = 1.0f;
	ResetSequenceInfo();
	InitBoneControllers();
	m_flTest = LC_BootSwitch( "lcscenetest" ) ? gpGlobals->time + 3.0f : 0.0f;
	// A probe of the gate scene with nobody at the controls: he starts at
	// the lead's goal and the scene starts by itself.
	m_flGateTest = 0.0f;
	m_iCueLook = -1;
	if( LC_BootSwitch( "lcgatetest" ) && m_bHaveLead )
	{
		UTIL_SetOrigin( pev, m_vLeadGoal );
		pev->angles.y = m_flLeadYaw;
		m_flGateTest = gpGlobals->time + 3.0f;
		m_flTest = 1.0e9f; // PlayerPos and the walk treat the player as present
		m_state = FS_DONE;
	}
	SetThink( &CLCFisherman::FishThink );
	pev->nextthink = gpGlobals->time + 0.1f;
	m_flLast = gpGlobals->time;
}

void CLCFisherman::SetSeq( const char *label )
{
	int seq = LookupSequence( label );

	if( seq < 0 || seq == pev->sequence )
		return;
	pev->sequence = seq;
	pev->frame = 0;
	pev->framerate = 1.0f;
	ResetSequenceInfo();
}

CBaseEntity *CLCFisherman::Player( void )
{
	return UTIL_PlayerByIndex( 1 );
}

// Where the player is. Under -lcscenetest (a probe with nobody at the
// controls) he is taken to stand where the scene's trigger would catch him.
Vector CLCFisherman::PlayerPos( void )
{
	CBaseEntity *pl = Player();

	if( m_flTest != 0.0f && m_iCueLook >= 0 )
	{
		// a probe of a cue: the player stands in the middle of its trigger
		const float *b = m_cue[m_iCueLook].box;

		return Vector(( b[0] + b[3] ) * 0.5f, ( b[1] + b[4] ) * 0.5f, b[2] + 36.0f );
	}
	if( m_flTest != 0.0f && m_bHaveTrigger )
	{
		// the edge of the trigger where he would walk in from where he is
		Vector from = pl ? pl->pev->origin : pev->origin;

		return Vector( LC_Clamp( from.x, m_trigger[0], m_trigger[3] ), LC_Clamp( from.y, m_trigger[1], m_trigger[4] ),
			m_trigger[2] + 36.0f );
	}
	return pl ? pl->pev->origin : pev->origin;
}

#if XASH_GAMECUBE
extern "C" void GC_ActorPose( int ent, const char *name, float cycle ) __attribute__(( weak ));
extern "C" void GC_ActorFace( int ent, const char *track, float start, float end ) __attribute__(( weak ));
// flags: 2 hold the last frame, 4 loop, 8 no fade in
extern "C" void GC_PropHinge( const float *pivot, float speed, float drag, float stop, float start ) __attribute__(( weak ));
extern "C" void GC_ActorSequence( int ent, const char *name, float start, float end, int flags ) __attribute__(( weak ));
#endif

#if XASH_GAMECUBE
// The game code and the renderer are one binary on GameCube: gestures go
// straight to the engine's table (engine/platform/gamecube/actor_gesture.c),
// which the renderer reads when it poses him.
// Weak: an engine built before the table existed still links, without gestures.
extern "C" void GC_ActorGesture( int ent, const char *name, float start, float end, int ntags, const float *tags ) __attribute__(( weak ));
#endif

void CLCFisherman::PlayGesture( lc_event_t *ev, float sceneStart )
{
#if XASH_GAMECUBE
	float tags[8];

	for( int k = 0; k < ev->ntags * 2; k++ )
		tags[k] = ev->tags[k] / 255.0f;
	if( GC_ActorGesture )
		GC_ActorGesture( ENTINDEX( edict()), ev->arg, sceneStart + ev->t0, sceneStart + ev->t1, ev->ntags, tags );
#endif
}

// "seq_Name" plays once; "seq_Name>seq_Idle:seconds" holds its last frame and
// then loops the idle (a scripted_sequence with a post-idle: he sits down
// and stays sitting).
void CLCFisherman::PlaySequence( lc_event_t *ev, float sceneStart )
{
	char name[64];
	const char *gt = strchr( ev->arg, '>' );
	int n = gt ? (int)( gt - ev->arg ) : (int)strlen( ev->arg );

	if( n > 63 )
		n = 63;
	memcpy( name, ev->arg, n );
	name[n] = 0;
	m_flSeqEnd = sceneStart + ev->t1;
	m_pszPost = NULL;
	if( gt )
	{
		const char *colon = strchr( gt, ':' );

		m_pszPost = gt + 1;
		m_flPostLen = colon ? atof( colon + 1 ) : 1.0f;
		if( m_flPostLen < 0.1f )
			m_flPostLen = 1.0f;
	}
#if XASH_GAMECUBE
	if( GC_ActorSequence )
		GC_ActorSequence( ENTINDEX( edict()), name, sceneStart + ev->t0, sceneStart + ev->t1, gt ? 2 : 0 );
#endif
	ALERT( at_console, "Lost Coast: fisherman sequence %s (%.1f s)\n", name, ev->t1 - ev->t0 );
}

void CLCFisherman::StartScene( lc_scene_t *sc )
{
	if( !sc )
		return;
	m_pScene = sc;
	m_flSceneStart = gpGlobals->time;
	for( int i = 0; i < sc->n; i++ )
		sc->ev[i].started = 0;
	m_state = FS_SCENE;
	ALERT( at_console, "Lost Coast: fisherman scene %s (%d events, %.1f s)\n", sc->file, sc->n, sc->end );
}

void CLCFisherman::Concept( const char *concept )
{
	// Pick one of the talker's scenes for this concept, at random.
	int len = 0, n, count = 0;
	char *d, *p, word[64], pick[64], text[LC_TEXT_MAX];

	if( FStringNull( m_iszTalker ) || !( d = LC_ReadText( STRING( m_iszTalker ), text, &len )))
		return;
	pick[0] = 0;
	for( p = d; p < d + len; )
	{
		char *eol = p;

		while( eol < d + len && *eol != '\n' )
			eol++;
		if( sscanf( p, "%63s%n", word, &n ) == 1 && !strcmp( word, concept ))
		{
			for( p += n; p < eol && sscanf( p, "%63s%n", word, &n ) == 1; p += n )
				if( RANDOM_LONG( 0, ++count - 1 ) == 0 )
					strcpy( pick, word );
		}
		p = eol + 1;
	}
	LC_FreeText( d, text );
	if( pick[0] )
	{
		lc_scene_t *sc = LC_LoadScene( pick );

		if( sc )
		{
			int st = m_state;

			StartScene( sc );
			m_state = st == FS_LEAD ? FS_LEAD : FS_SCENE;
		}
	}
}

void CLCFisherman::FaceYaw( float yaw, float interval )
{
	pev->angles.y = UTIL_ApproachAngle( yaw, pev->angles.y, pev->yaw_speed * interval );
}

BOOL CLCFisherman::WalkTo( const Vector &goal, float interval, float stopdist, BOOL follow_z )
{
	Vector d = goal - pev->origin;
	float dist2 = sqrtf( d.x * d.x + d.y * d.y );
	float speed = m_flGroundSpeed > 1.0f ? m_flGroundSpeed : 50.0f;
	float step;

	if( dist2 <= stopdist + 0.5f )
	{
		m_bMoving = FALSE;
		return TRUE;
	}
	m_bMoving = TRUE;
	{
		// He turns to where he is going before he sets off: walking at
		// full speed while still turned away slid him sideways and
		// backwards (a half turn takes two seconds at his yaw speed).
		float want = UTIL_VecToYaw( d ), err = want - pev->angles.y;

		while( err > 180.0f ) err -= 360.0f;
		while( err < -180.0f ) err += 360.0f;
		FaceYaw( want, interval );
		if( fabs( err ) > 60.0f )
		{
			SetSeq( "idle" );
			return FALSE;
		}
	}
	SetSeq( "walk" );
	step = speed * interval;
	if( step > dist2 - stopdist )
		step = dist2 - stopdist;
	pev->origin.x += d.x / dist2 * step;
	pev->origin.y += d.y / dist2 * step;
	if( follow_z ) // node-graph floor: follow the waypoint heights
		pev->origin.z += d.z * ( step / ( dist2 - stopdist + step ));
	UTIL_SetOrigin( pev, pev->origin );
	return FALSE;
}

// CAI_BaseActor::UpdateHeadControl, on four controllers: the head takes
// what it can of the turn, then the spine, then the body.
void CLCFisherman::UpdateLook( float interval )
{
	float want[4] = { 0, 0, 0, 0 };
	CBaseEntity *pl = Player();
	int i;

	if( m_bLook && ( pl || m_flTest != 0.0f ))
	{
		Vector eye = pev->origin + Vector( 0, 0, 64 );
		Vector to = PlayerPos() + Vector( 0, 0, 28 ) - eye;
		float yaw = UTIL_AngleDiff( UTIL_VecToYaw( to ), pev->angles.y );
		float pitch = UTIL_VecToAngles( to ).x;
		float rest = yaw, reach = 0;

		for( i = 0; i < m_nLook; i++ )
			if( i != 1 )
				reach += Q_max( fabs( m_lookRange[i][0] ), fabs( m_lookRange[i][1] ));
		// out of reach behind him: Source drops the look rather than twist
		if( fabs( yaw ) > reach )
			rest = pitch = 0;
		for( i = 0; i < 4 && i < m_nLook; i++ )
		{
			float lo = m_lookRange[i][0], hi = m_lookRange[i][1];

			if( i == 1 )
				want[i] = LC_Clamp( pitch, lo, hi );
			else
			{
				want[i] = LC_Clamp( rest, lo, hi );
				rest -= want[i];
			}
		}
	}
	for( i = 0; i < m_nLook; i++ )
	{
		float lo = m_lookRange[i][0], hi = m_lookRange[i][1];
		float dlo = m_lookRange[i][2], dhi = m_lookRange[i][3];

		m_look[i] = LC_Approach( want[i], m_look[i], 120.0f * interval );
		(void)dlo;
		(void)dhi;
#if XASH_GAMECUBE
		// Each look pose is a blend of whole delta poses (head, spine, coat).
		// A bone controller adds to one Euler angle and turned him about the
		// wrong axis, so the pose goes to the renderer's layer instead.
		static const char *const pose[4] = { "look_head_yaw", "look_head_pitch", "look_spine_yaw", "look_body_yaw" };

		if( hi > lo && i < 4 && GC_ActorPose )
		{
			// The yaw poses run from a left turn at their low end to a right
			// turn at their high end (measured on the baked poses); m_look
			// is the turn to the left. Pitch runs down to up as m_look does.
			float c = ( m_look[i] - lo ) / ( hi - lo );

			GC_ActorPose( ENTINDEX( edict()), pose[i], i == 1 ? c : 1.0f - c );
		}
#endif
	}
}

void CLCFisherman::RunScene( float interval )
{
	float t = gpGlobals->time - m_flSceneStart;
	CBaseEntity *pl = Player();
	BOOL moving = FALSE;
	lc_scene_t *sc = m_pScene;

	m_bLook = m_bFace = FALSE;
	for( int i = 0; i < sc->n; i++ )
	{
		lc_event_t *ev = &sc->ev[i];

		if( t < ev->t0 - ( ev->type == LCE_SPEAK ? LC_SPEAK_LEAD : 0.0f ))
			continue;
		switch( ev->type )
		{
		case LCE_SPEAK:
			if( !ev->started )
				EMIT_SOUND_DYN( ENT( pev ), CHAN_VOICE, ev->arg, ev->a > 0 ? ev->a : 1.0f,
					ev->b > 0 ? ev->b : ATTN_NORM, 0, PITCH_NORM );
			break;
		case LCE_LOOKAT:
			if( t <= ev->t1 )
				m_bLook = TRUE;
			break;
		case LCE_FACE:
			if( t <= ev->t1 )
				m_bFace = TRUE;
			break;
		case LCE_GESTURE:
			if( !ev->started )
				PlayGesture( ev, m_flSceneStart );
			break;
		case LCE_FLEX:
#if XASH_GAMECUBE
			if( !ev->started && GC_ActorFace )
				GC_ActorFace( ENTINDEX( edict()), ev->arg, m_flSceneStart + ev->t0, m_flSceneStart + ev->t1 );
#endif
			break;
		case LCE_SEQUENCE:
			if( !ev->started )
			{
				// A scripted_sequence has him walk to its place first: it
				// waits for the walk the scene set him on before it (to the
				// bench, which the scene gives a second and a half).
				BOOL walking = FALSE;

				for( int j = 0; j < sc->n; j++ )
				{
					const lc_event_t *w = &sc->ev[j];

					if( w->type == LCE_MOVETO && w->arg[0] == '@' && w->started != 2 && w->t0 <= ev->t0 )
						walking = TRUE;
				}
				if( walking )
					continue; // (not started yet)
				// (from now: its length is the animation's, not the scene's)
				PlaySequence( ev, gpGlobals->time - ev->t0 );
			}
			break;
		case LCE_BODY:
			// bits of his body: 1 his weapon is gone, 2 a prop is in his
			// hand; a negative number clears those bits
			if( !ev->started )
			{
				if( ev->a < 0 )
					pev->body &= ~(int)( -ev->a );
				else
					pev->body |= (int)ev->a;
			}
			break;
		case LCE_HINGE:
			if( !ev->started )
			{
				// The map's env_physexplosion on its phys_hinge props (the
				// gate he has just unlocked). The props are the renderer's;
				// the bake worked the swing out of the same entities.
				float pv[3], speed = 0.0f, stop = 0.0f;

				float b[6];
				int got = sscanf( ev->arg, "@%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f", &pv[0], &pv[1], &pv[2], &speed, &stop,
					&b[0], &b[1], &b[2], &b[3], &b[4], &b[5] );

				ev->started = 1;
				if( GC_PropHinge && got >= 5 )
					GC_PropHinge( pv, speed, 0.0f, stop, gpGlobals->time );
				if( ev->a > 0 )
				{
					edict_t *e = INDEXENT( (int)ev->a );

					if( got == 11 )
						LC_BlockerTrace( "shut", b, ENT( pev ));
					if( e && !e->free && FClassnameIs( e, "lc_blocker" ))
					{
						e->v.solid = SOLID_NOT;
						UTIL_SetOrigin( &e->v, e->v.origin );
						UTIL_Remove( CBaseEntity::Instance( e ));
					}
					ev->a = 0;
					if( got == 11 )
						LC_BlockerTrace( "open", b, ENT( pev ));
				}
			}
			break;
		case LCE_MOVETO:
			// walks on past the event's end until he gets there
			if( ev->arg[0] == '@' )
			{
				// to a place the map names, then turned as it is turned;
				// not while a sequence has him (he is opening the gate)
				Vector to;
				float yaw = 0.0f;

				// The scene's next walk takes over from one he has not
				// finished (still turning to the marker's facing): both at
				// once pulled him to and fro on the spot.
				for( int j = 0; j < sc->n && ev->started != 2; j++ )
				{
					const lc_event_t *w = &sc->ev[j];

					if( w != ev && w->type == LCE_MOVETO && w->arg[0] == '@' && w->t0 > ev->t0 && t >= w->t0 )
						ev->started = 2;
				}
				if( ev->started == 2 || gpGlobals->time < m_flSeqEnd
					|| sscanf( ev->arg, "@%f,%f,%f,%f", &to.x, &to.y, &to.z, &yaw ) != 4 )
					break;
				if( WalkTo( to, interval, 8.0f, FALSE ))
				{
					float d = yaw - pev->angles.y;

					while( d > 180.0f ) d -= 360.0f;
					while( d < -180.0f ) d += 360.0f;
					FaceYaw( yaw, interval );
					if( fabs( d ) < 4.0f )
						ev->started = 2;
					else
						moving = TRUE; // still turning: nothing else turns him
				}
				else
					moving = TRUE;
				break;
			}
			if(( pl || m_flTest != 0.0f ) && ev->started != 2 )
			{
				if( WalkTo( PlayerPos(), interval, ev->a, FALSE ))
					ev->started = 2;
				else
					moving = TRUE;
			}
			break;
		}
		if( !ev->started )
			ev->started = 1;
	}
	if( m_bFace && ( pl || m_flTest != 0.0f ) && !moving && gpGlobals->time >= m_flSeqEnd )
		FaceYaw( UTIL_VecToYaw( PlayerPos() - pev->origin ), interval );
	if( !moving )
		SetSeq( "idle" );
	// (a scene is not over while a place it sends him to is still ahead, or
	// while its last sequence has not begun)
	for( int i = 0; i < sc->n && !moving; i++ )
	{
		if(( sc->ev[i].type == LCE_MOVETO && sc->ev[i].arg[0] == '@' && sc->ev[i].started != 2 )
			|| ( sc->ev[i].type == LCE_SEQUENCE && !sc->ev[i].started ))
			moving = TRUE;
	}
	if( t >= sc->end && !moving )
	{
		m_pScene = NULL;
		m_bLook = TRUE;
		if( m_state == FS_SCENE && m_bHaveLead )
		{
			m_state = FS_LEAD;
			m_nRoute = LC_Route( pev->origin, m_vLeadGoal, m_route, LC_MAX_ROUTE );
			m_iRoute = 0;
			m_flNextTalk = gpGlobals->time + 5.0f;
			ALERT( at_console, "Lost Coast: fisherman leads to %.0f %.0f %.0f over %d waypoints\n",
				m_vLeadGoal.x, m_vLeadGoal.y, m_vLeadGoal.z, m_nRoute );
		}
		else if( m_state == FS_SCENE )
			m_state = FS_DONE;
	}
}

// ai_goal_lead / CAI_LeadBehavior: lead while the player keeps within
// LeadDistance, wait for him otherwise, and with Retrieve set go back for
// him once he is lost, until he is within RetrieveDistance again.
void CLCFisherman::RunLead( float interval )
{
	CBaseEntity *pl = Player();
	float pd = pl ? ( pl->pev->origin - pev->origin ).Length() : 0.0f;
	static int test = -1;

	if( test < 0 )
		test = m_flTest != 0.0f ? 1 : 0;
	if( test )
		pd = 0.0f; // probe without a player at the controls: he walks on

	m_bLook = pl && pd < 512.0f;
	if( m_iRoute >= m_nRoute )
	{
		SetSeq( "idle" );
		FaceYaw( m_flLeadYaw, interval );
		if( m_state != FS_DONE )
			ALERT( at_console, "Lost Coast: fisherman reached the lead goal\n" );
		m_state = FS_DONE;
		return;
	}
	if( m_bRetrieving )
	{
		if( !pl || WalkTo( pl->pev->origin, interval, m_flRetrieveDist, FALSE ))
		{
			m_bRetrieving = FALSE;
			Concept( "LeadRetrieve" );
			m_nRoute = LC_Route( pev->origin, m_vLeadGoal, m_route, LC_MAX_ROUTE );
			m_iRoute = 0;
		}
		return;
	}
	if( pd > m_flLeadDist )
	{
		SetSeq( "idle" );
		if( pl )
			FaceYaw( UTIL_VecToYaw( pl->pev->origin - pev->origin ), interval );
		if( !m_bWaiting )
		{
			m_bWaiting = TRUE;
			m_flNextTalk = gpGlobals->time + 3.0f;
		}
		if( gpGlobals->time >= m_flNextTalk )
		{
			m_flNextTalk = gpGlobals->time + RANDOM_FLOAT( 8.0f, 12.0f );
			if( pd > m_flLeadDist * 2.0f )
			{
				m_bRetrieving = TRUE;
				Concept( "LeadComingBack" );
			}
		}
		return;
	}
	m_bWaiting = FALSE;
	if( WalkTo( m_route[m_iRoute], interval, m_iRoute == m_nRoute - 1 ? 4.0f : 16.0f ))
		m_iRoute++;
}

// The map's other triggers of his scenes: his shouts up the cliff to the
// player (trigger_once, and a trigger_look on the rappelling soldiers'
// rope). As Source's trigger_look: the player has to look within the
// cosine at the target for looktime seconds; once the timeout from when he
// walked in has run out the trigger fires OnTimeout instead, which this map
// connects to nothing, so the scene does not play. A cue that fires while he
// is busy with his gate scene plays when it is over.
void CLCFisherman::RunCues( CBaseEntity *pl )
{
	float now = gpGlobals->time;

	for( int i = 0; i < m_nCues; i++ )
	{
		lc_cue_t *c = &m_cue[i];

		if( c->done )
			continue;
		if( m_flGateTest > 0 )
		{
			// the gate probe: after the gate scene, each cue in turn, the
			// player taken to stand in it (and to look where it wants)
			if( !c->pending && m_bGateDone && m_state == FS_DONE )
			{
				if( m_flCueTest == 0.0f )
					m_flCueTest = now + 4.0f;
				if( now >= m_flCueTest )
				{
					c->pending = TRUE;
					m_iCueLook = i;
					m_flCueTest = now + 8.0f;
				}
			}
		}
		else if( pl && !c->pending && LC_CueWatch( c, pl ))
			continue; // timed out
		// (not over the gate scene itself, nor before he has sat down)
		if( c->pending && m_bGateDone && !m_pszPost && ( m_state == FS_DONE
			|| ( m_state == FS_SCENE && m_pScene != LC_LoadScene( STRING( m_iszGateScene )))))
		{
			c->done = TRUE;
			m_pScene = NULL;
			StartScene( LC_LoadScene( STRING( c->scene )));
		}
	}
}

void CLCFisherman::FishThink( void )
{
	float interval = gpGlobals->time - m_flLast;
	CBaseEntity *pl = Player();

	m_flLast = gpGlobals->time;
	if( interval > 0.5f )
		interval = 0.5f;
	StudioFrameAdvance();
	pev->nextthink = gpGlobals->time + 0.1f;

	// The idle that follows a sequence, looping, from where it ended.
	if( m_pszPost && gpGlobals->time >= m_flSeqEnd )
	{
		char name[64];
		const char *colon = strchr( m_pszPost, ':' );
		int n = colon ? (int)( colon - m_pszPost ) : (int)strlen( m_pszPost );

		if( n > 63 )
			n = 63;
		memcpy( name, m_pszPost, n );
		name[n] = 0;
#if XASH_GAMECUBE
		if( GC_ActorSequence )
			GC_ActorSequence( ENTINDEX( edict()), name, m_flSeqEnd, m_flSeqEnd + m_flPostLen, 4 | 8 );
#endif
		m_pszPost = NULL;
		m_flSeqEnd = gpGlobals->time + 1.0e6f; // he stays put from here on
	}
	// The gate: the map's trigger there starts his keys scene and ends the lead.
	if( m_bHaveGate && !m_bGateDone && !FStringNull( m_iszGateScene )
		&& ( m_state == FS_LEAD || m_state == FS_DONE ) && !m_bRetrieving )
	{
		BOOL go = m_flGateTest > 0 && gpGlobals->time >= m_flGateTest;

		if( pl )
		{
			const Vector &o = pl->pev->origin;

			go |= o.x >= m_gate[0] && o.y >= m_gate[1] && o.z >= m_gate[2] - 36
				&& o.x <= m_gate[3] && o.y <= m_gate[4] && o.z <= m_gate[5] + 36;
		}
		if( go )
		{
			m_bGateDone = TRUE;
			m_bHaveLead = FALSE; // lead_to_gate,Deactivate
			m_pScene = NULL;
			StartScene( LC_LoadScene( STRING( m_iszGateScene )));
		}
	}
	// The nag at the open gate. The trigger fires on entry and again every
	// wait seconds while the player stays; each firing turns the speaker on,
	// which speaks a moment later and then at its own gap (env_speaker).
	if( m_bHaveNag && m_bGateDone && !FStringNull( m_iszNagConcept ) && m_state == FS_DONE )
	{
		if( m_flNagFrom == 0.0f )
		{
			m_flNagFrom = gpGlobals->time + m_nagDelay[0];
			ALERT( at_console, "Lost Coast: fisherman nags (%s) from %.1f s on, every %.0f to %.0f s\n", STRING( m_iszNagConcept ), m_nagDelay[0], m_nagDelay[1], m_nagDelay[2] );
		}
		if( pl && gpGlobals->time >= m_flNagFrom )
		{
			const Vector &o = pl->pev->origin;

			// (the gate probe has no player at the controls: as if he stood there)
			if( m_flGateTest > 0 || ( o.x >= m_nag[0] && o.y >= m_nag[1] && o.z >= m_nag[2] - 36
				&& o.x <= m_nag[3] && o.y <= m_nag[4] && o.z <= m_nag[5] + 36 ))
			{
				if( gpGlobals->time >= m_flNagTouch )
				{
					m_flNagTouch = gpGlobals->time + ( m_nagDelay[3] > 0 ? m_nagDelay[3] : 1.0f );
					m_flNagNext = gpGlobals->time + 0.1f;
				}
				if( m_flNagNext > 0 && gpGlobals->time >= m_flNagNext )
				{
					m_flNagNext = gpGlobals->time + RANDOM_FLOAT( m_nagDelay[1], m_nagDelay[2] );
					Concept( STRING( m_iszNagConcept ));
				}
			}
			else
				m_flNagNext = 0; // OnEndTouch: the speaker is turned off
		}
	}
	RunCues( pl );
	switch( m_state )
	{
	case FS_WAIT:
	{
		BOOL go = FALSE;

		if( m_flTest > 0 && gpGlobals->time >= m_flTest )
			go = TRUE;
		if( pl && m_bHaveTrigger )
		{
			const Vector &o = pl->pev->origin;

			go |= o.x >= m_trigger[0] && o.y >= m_trigger[1] && o.z >= m_trigger[2] - 36
				&& o.x <= m_trigger[3] && o.y <= m_trigger[4] && o.z <= m_trigger[5] + 36;
		}
		if( go && !FStringNull( m_iszScene ))
			StartScene( LC_LoadScene( STRING( m_iszScene )));
		break;
	}
	case FS_SCENE:
		RunScene( interval );
		break;
	case FS_LEAD:
		if( m_pScene )
		{
			// a guide line plays over the lead without stopping it
			if( gpGlobals->time - m_flSceneStart >= m_pScene->end )
				m_pScene = NULL;
			else
			{
				float t = gpGlobals->time - m_flSceneStart;

				for( int i = 0; i < m_pScene->n; i++ )
				{
					lc_event_t *ev = &m_pScene->ev[i];

					if( t >= ev->t0 - ( ev->type == LCE_SPEAK ? LC_SPEAK_LEAD : 0.0f ) && !ev->started )
					{
						ev->started = 1;
						if( ev->type == LCE_GESTURE )
							PlayGesture( ev, m_flSceneStart );
						if( ev->type == LCE_SPEAK )
							EMIT_SOUND_DYN( ENT( pev ), CHAN_VOICE, ev->arg, ev->a > 0 ? ev->a : 1.0f,
								ev->b > 0 ? ev->b : ATTN_NORM, 0, PITCH_NORM );
					}
				}
			}
		}
		RunLead( interval );
		break;
	case FS_DONE:
		SetSeq( "idle" );
		if( m_bHaveLead && m_iRoute >= m_nRoute && m_nRoute > 0 )
			FaceYaw( m_flLeadYaw, interval ); // the goal marker's facing
		if( pl )
			m_bLook = ( pl->pev->origin - pev->origin ).Length() < 256.0f;
		break;
	}
	UpdateLook( interval );
	// Think again when the scene's next event is due rather than up to a
	// tenth of a second after it (his lines came in late by that much).
	if( m_pScene )
	{
		for( int i = 0; i < m_pScene->n; i++ )
		{
			const lc_event_t *ev = &m_pScene->ev[i];
			float due = m_flSceneStart + ev->t0 - ( ev->type == LCE_SPEAK ? LC_SPEAK_LEAD : 0.0f );

			if( !ev->started && due > gpGlobals->time && due < pev->nextthink )
				pev->nextthink = due;
		}
	}
	{
		static int logs;
		static float next;

		if( logs < 40 && gpGlobals->time >= next && m_state != FS_WAIT )
		{
			logs++;
			next = gpGlobals->time + 2.0f;
			ALERT( at_console, "Lost Coast: fisherman state=%d at %.0f %.0f %.0f yaw=%.0f seq=%d look=%.0f/%.0f/%.0f/%.0f\n",
				m_state, pev->origin.x, pev->origin.y, pev->origin.z, pev->angles.y, pev->sequence,
				m_look[0], m_look[1], m_look[2], m_look[3] );
		}
	}
}

//=========================================================
// lc_cannon: the monastery gun shelling the town. The map's
// chain (trigger_once -> logic_timer cannon_fire_timer ->
// logic_case -> relay -> point_template -> env_headcrabcanister)
// flattened by lostcoast-gc bake_lostcoast_studio.py:
//  - quiet until the player walks into the trigger in the
//    monastery, which fires one shot at once
//  - then one of the shots at random every lo..hi seconds
//  - until the player reaches the trigger that stops the timer
// A shot is launch position, impact position, impact pitch and
// yaw, flight time and flight speed; the engine flies it.
//=========================================================
#if XASH_GAMECUBE
extern "C" void GC_CanisterLaunch( const float *launch, const float *impact, float pitch, float yaw,
	float flightTime, float flightSpeed ) __attribute__(( weak ));
#endif

#define LC_CANNON_SHOTS	8

class CLCCannon : public CBaseEntity
{
public:
	void Spawn( void );
	void KeyValue( KeyValueData *pkvd );
	void EXPORT CannonThink( void );
	void Fire( int shot );
	BOOL PlayerIn( const float *box );

	float	m_start[6], m_stop[6];
	BOOL	m_bHaveStart, m_bHaveStop;
	float	m_lo, m_hi;
	float	m_shot[LC_CANNON_SHOTS][10];
	BOOL	m_bShot[LC_CANNON_SHOTS];
	int	m_first;
	BOOL	m_bOn, m_bDone;
	float	m_flNext;
};

LINK_ENTITY_TO_CLASS( lc_cannon, CLCCannon )

void CLCCannon::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "lc_start" ))
	{
		m_bHaveStart = sscanf( pkvd->szValue, "%f %f %f %f %f %f", &m_start[0], &m_start[1], &m_start[2],
			&m_start[3], &m_start[4], &m_start[5] ) == 6;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_stop" ))
	{
		m_bHaveStop = sscanf( pkvd->szValue, "%f %f %f %f %f %f", &m_stop[0], &m_stop[1], &m_stop[2],
			&m_stop[3], &m_stop[4], &m_stop[5] ) == 6;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_interval" ))
	{
		sscanf( pkvd->szValue, "%f %f", &m_lo, &m_hi );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_first" ))
	{
		m_first = atoi( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( !strncmp( pkvd->szKeyName, "lc_shot", 7 ))
	{
		int n = atoi( pkvd->szKeyName + 7 ) - 1;

		if( n >= 0 && n < LC_CANNON_SHOTS )
		{
			float *v = m_shot[n];

			m_bShot[n] = sscanf( pkvd->szValue, "%f %f %f %f %f %f %f %f %f %f", v, v + 1, v + 2, v + 3, v + 4,
				v + 5, v + 6, v + 7, v + 8, v + 9 ) == 10;
		}
		pkvd->fHandled = TRUE;
	}
	else
		CBaseEntity::KeyValue( pkvd );
}

void CLCCannon::Spawn( void )
{
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	pev->effects |= EF_NODRAW;
	if( m_hi < m_lo )
		m_hi = m_lo;
	if( m_lo <= 0 )
	{
		m_lo = 30;
		m_hi = 60;
	}
	// a probe with nobody at the controls: start firing, and often
	if( LC_BootSwitch( "lccannontest" ))
	{
		m_bOn = TRUE;
		m_lo = 6;
		m_hi = 8;
		m_flNext = gpGlobals->time + 4.0f;
	}
	SetThink( &CLCCannon::CannonThink );
	pev->nextthink = gpGlobals->time + 0.5f;
}

BOOL CLCCannon::PlayerIn( const float *box )
{
	CBaseEntity *pl = UTIL_PlayerByIndex( 1 );

	if( !pl )
		return FALSE;
	const Vector &o = pl->pev->origin;

	return o.x >= box[0] && o.y >= box[1] && o.z >= box[2] - 36 && o.x <= box[3] && o.y <= box[4] && o.z <= box[5] + 36;
}

void CLCCannon::Fire( int shot )
{
	if( shot < 0 || shot >= LC_CANNON_SHOTS || !m_bShot[shot] )
		return;
#if XASH_GAMECUBE
	if( GC_CanisterLaunch )
		GC_CanisterLaunch( &m_shot[shot][0], &m_shot[shot][3], m_shot[shot][6], m_shot[shot][7], m_shot[shot][8], m_shot[shot][9] );
#endif
	ALERT( at_console, "Lost Coast: cannon fires canister %d\n", shot + 1 );
}

void CLCCannon::CannonThink( void )
{
	pev->nextthink = gpGlobals->time + 0.2f;
	if( m_bDone )
		return;
	if( !m_bOn )
	{
		if( m_bHaveStart && PlayerIn( m_start ))
		{
			m_bOn = TRUE;
			Fire( m_first - 1 );
			m_flNext = gpGlobals->time + RANDOM_FLOAT( m_lo, m_hi );
		}
		return;
	}
	if( m_bHaveStop && PlayerIn( m_stop ))
	{
		m_bDone = TRUE;
		return;
	}
	if( gpGlobals->time >= m_flNext )
	{
		int tries;

		// logic_case PickRandom: any of the cases
		for( tries = 0; tries < 16; tries++ )
		{
			int n = RANDOM_LONG( 0, LC_CANNON_SHOTS - 1 );

			if( m_bShot[n] )
			{
				Fire( n );
				break;
			}
		}
		m_flNext = gpGlobals->time + RANDOM_FLOAT( m_lo, m_hi );
	}
}

//=========================================================
// monster_lc_soldier: a Combine soldier the map keeps in a point_template
// until a trigger_once or trigger_look ForceSpawns his squad (the cliff
// path's first squads). He stands hidden at his template spot until then;
// lc_spawn is the trigger (as the fisherman's lc_cueN, without a scene),
// lc_squad the template's name. For now he appears and stands at idle:
// his AI is the next step.
//=========================================================
// Weapon_SMG1.NPC_Single (game_sounds_weapons.txt): volume 0.7, pitch
// 95-105, SNDLVL_GUNFIRE (140 dB: attenuation 20 / (140 - 50))
#define LC_SMG_SHOT	"weapons/smg1/npc_smg1_fire1.wav"
#if XASH_GAMECUBE
// The engine's muzzle flash temp entity (cl_tent.c R_MuzzleFlash, HL2's
// effects/muzzleflash1-3 baked as its sprites); weak: an engine without it links.
extern "C" void GC_MuzzleFlash( const float *pos, int type ) __attribute__(( weak ));
#endif

class CLCSoldier : public CBaseAnimating
{
public:
	void Spawn( void );
	void Precache( void ) { PRECACHE_MODEL( STRING( pev->model )); PRECACHE_SOUND( LC_SMG_SHOT ); }
	void KeyValue( KeyValueData *pkvd );
	void EXPORT SoldierThink( void );
	int ObjectCaps( void ) { return FCAP_DONT_SAVE; }
	void Killed( entvars_t *pevAttacker, int iGib );
	int TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
private:
	void Fight( CBaseEntity *pl, float interval );
	void Seq( const char *label, BOOL restart );
	lc_cue_t	m_spawn;
	BOOL		m_bHaveSpawn, m_bOut, m_bAlert;
	string_t	m_iszSquad;
	float		m_flTest, m_flLast;
	float		m_flNextBurst, m_flBurstEnd, m_flNextShot, m_flFlinchEnd;
};
LINK_ENTITY_TO_CLASS( monster_lc_soldier, CLCSoldier )

void CLCSoldier::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "lc_spawn" ))
	{
		m_bHaveSpawn = LC_ParseCue( &m_spawn, pkvd->szValue, NULL, 0 );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_squad" ))
	{
		m_iszSquad = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CBaseAnimating::KeyValue( pkvd );
}

void CLCSoldier::Spawn( void )
{
	Precache();
	SET_MODEL( ENT( pev ), STRING( pev->model ));
	UTIL_SetSize( pev, Vector( -13, -13, 0 ), Vector( 13, 13, 72 ));
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	pev->takedamage = DAMAGE_NO;
	pev->health = 50;		// sk_combine_s_health
	pev->yaw_speed = 180;
	pev->effects |= EF_NODRAW;	// in the template until his squad is spawned
	pev->sequence = LookupSequence( "idle" );
	if( pev->sequence < 0 )
		pev->sequence = 0;
	pev->frame = 0;
	pev->framerate = 1.0f;
	ResetSequenceInfo();
	// A probe with nobody at the controls: the squad comes out by itself.
	m_flTest = LC_BootSwitch( "lcsquadtest" ) ? gpGlobals->time + 3.0f : 0.0f;
	SetThink( &CLCSoldier::SoldierThink );
	pev->nextthink = gpGlobals->time + 0.2f;
}

void CLCSoldier::SoldierThink( void )
{
	CBaseEntity *pl = UTIL_PlayerByIndex( 1 );
	float interval = gpGlobals->time - m_flLast;

	m_flLast = gpGlobals->time;
	pev->nextthink = gpGlobals->time + ( m_bOut ? 0.05f : 0.2f );
	if( m_bOut )
	{
		StudioFrameAdvance();
		Fight( pl, interval > 0.25f ? 0.25f : interval );
		return;
	}

	if( !m_bHaveSpawn || ( m_flTest > 0 && gpGlobals->time >= m_flTest ))
		m_spawn.pending = TRUE; // (made by his squad's monster_lc_squad: out at once)
	else if( m_bHaveSpawn && pl && !m_spawn.done && !m_spawn.pending && LC_CueWatch( &m_spawn, pl ))
		return; // timed out: his squad stays in the template
	if( !m_spawn.pending )
		return;
	m_bOut = TRUE;
	pev->effects &= ~EF_NODRAW;
	pev->solid = SOLID_BBOX;
	pev->takedamage = DAMAGE_YES;
	pev->flags |= FL_MONSTER;
	UTIL_SetOrigin( pev, pev->origin );
	pev->animtime = gpGlobals->time;
	ALERT( at_console, "Lost Coast: soldier of %s spawns at %.0f %.0f %.0f\n",
		FStringNull( m_iszSquad ) ? "?" : STRING( m_iszSquad ), pev->origin.x, pev->origin.y, pev->origin.z );
}

void CLCSoldier::Seq( const char *label, BOOL restart )
{
	int seq = LookupSequence( label );

	if( seq < 0 || ( seq == pev->sequence && !restart ))
		return;
	pev->sequence = seq;
	pev->frame = 0;
	pev->framerate = 1.0f;
	ResetSequenceInfo();
}

// What an npc_combine_s does once he has seen the player, cut to its core:
// he turns to face him, holds his SMG up (CombatIdle1_SMG1) and fires
// bursts while he can see him (shootSMG1s), 3 to 5 rounds at sk_npc_dmg_smg1
// (3) with the SMG's spread, a second or two apart. He does not move yet.
void CLCSoldier::Fight( CBaseEntity *pl, float interval )
{
	if( pev->deadflag != DEAD_NO || !pl || !pl->IsAlive())
		return;
	Vector eye = pev->origin + Vector( 0, 0, 60 );
	Vector target = pl->pev->origin + pl->pev->view_ofs * 0.8f;
	Vector to = target - eye;
	float dist = to.Length();
	TraceResult tr;
	BOOL sees = FALSE;

	if( dist < 2048.0f )
	{
		UTIL_TraceLine( eye, target, ignore_monsters, ENT( pev ), &tr );
		sees = tr.flFraction >= 1.0f || tr.pHit == pl->edict();
	}
	if( sees && !m_bAlert )
	{
		m_bAlert = TRUE;
		m_flNextBurst = gpGlobals->time + RANDOM_FLOAT( 0.6f, 1.2f ); // his reaction time
		ALERT( at_console, "Lost Coast: soldier at %.0f %.0f %.0f sees the player (%.0f units)\n",
			pev->origin.x, pev->origin.y, pev->origin.z, dist );
	}
	if( !m_bAlert )
		return;
	pev->angles.y = UTIL_ApproachAngle( UTIL_VecToYaw( to ), pev->angles.y, pev->yaw_speed * interval );
	if( gpGlobals->time < m_flFlinchEnd )
		return;
	float off = fabs( UTIL_AngleDiff( UTIL_VecToYaw( to ), pev->angles.y ));

	if( m_flBurstEnd > gpGlobals->time )
	{
		if( gpGlobals->time >= m_flNextShot )
		{
			Vector dir = to.Normalize();

			m_flNextShot = gpGlobals->time + 0.075f; // the SMG1's cycle
			pev->effects |= EF_MUZZLEFLASH;
			// From the SMG's own muzzle (the bake carries its "muzzle"
			// attachment onto his hand), as Source fires and flashes there.
			Vector muzzle, ang;
			GetAttachment( 0, muzzle, ang );
			if(( muzzle - pev->origin ).Length() < 96.0f )
				eye = muzzle;
#if XASH_GAMECUBE
			if( GC_MuzzleFlash )
				GC_MuzzleFlash( eye, RANDOM_LONG( 0, 2 ) + 30 ); // 64 texels at 0.3: 19 units
#endif
			EMIT_SOUND_DYN( ENT( pev ), CHAN_WEAPON, LC_SMG_SHOT, 0.7f, 20.0f / 90.0f, 0, RANDOM_LONG( 95, 105 ));
			FireBullets( 1, eye, dir, VECTOR_CONE_5DEGREES, 2048, BULLET_MONSTER_MP5, 2, 3, pev );
		}
		return;
	}
	Seq( "combatidle", FALSE );
	if( sees && off < 15.0f && gpGlobals->time >= m_flNextBurst )
	{
		Seq( "shoot", TRUE );
		m_flBurstEnd = gpGlobals->time + RANDOM_LONG( 3, 5 ) * 0.075f;
		m_flNextShot = gpGlobals->time;
		m_flNextBurst = m_flBurstEnd + RANDOM_FLOAT( 1.0f, 2.0f );
		static int s_logs;
		if( s_logs < 24 )
		{
			s_logs++;
			ALERT( at_console, "Lost Coast: soldier at %.0f %.0f %.0f fires a burst (player health %.0f)\n",
				pev->origin.x, pev->origin.y, pev->origin.z, pl->pev->health );
		}
	}
}

int CLCSoldier::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	if( pev->deadflag != DEAD_NO )
		return 0;
	if( !m_bAlert )
		m_flNextBurst = gpGlobals->time + 0.5f;
	m_bAlert = TRUE; // shot at: he knows where you are
	if( flDamage >= 10.0f )
	{
		Seq( "flinch", TRUE );
		m_flFlinchEnd = gpGlobals->time + 0.5f;
	}
	return CBaseEntity::TakeDamage( pevInflictor, pevAttacker, flDamage, bitsDamageType );
}

void CLCSoldier::Killed( entvars_t *pevAttacker, int iGib )
{
	pev->deadflag = DEAD_DEAD;
	pev->takedamage = DAMAGE_NO;
	pev->solid = SOLID_NOT;
	Seq( "dead", TRUE );
	pev->framerate = 0;
	ALERT( at_console, "Lost Coast: soldier at %.0f %.0f %.0f is down\n", pev->origin.x, pev->origin.y, pev->origin.z );
}

//=========================================================
// monster_lc_squad: one point_template squad of Combine soldiers, waiting
// for the trigger that ForceSpawns it (lc_spawn, as the fisherman's
// lc_cueN). Its soldiers (lc_soldiers "x y z yaw;..." with the template's
// model) are only made then: twelve soldiers standing hidden from the map's
// start took the last few KB of heap the fisherman's voice lines open with.
//=========================================================
#define LC_SQUAD_MAX	4

class CLCSquad : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void ) { if( !FStringNull( pev->model )) PRECACHE_MODEL( STRING( pev->model )); }
	void KeyValue( KeyValueData *pkvd );
	void EXPORT SquadThink( void );
	int ObjectCaps( void ) { return FCAP_DONT_SAVE; }
private:
	lc_cue_t	m_spawn;
	BOOL		m_bHaveSpawn;
	float		m_sol[LC_SQUAD_MAX][4];
	int		m_nSol;
	float		m_flTest;
};
LINK_ENTITY_TO_CLASS( monster_lc_squad, CLCSquad )

void CLCSquad::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "lc_spawn" ))
	{
		m_bHaveSpawn = LC_ParseCue( &m_spawn, pkvd->szValue, NULL, 0 );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "lc_soldiers" ))
	{
		const char *p = pkvd->szValue;
		int n;

		for( m_nSol = 0; m_nSol < LC_SQUAD_MAX && sscanf( p, " %f %f %f %f%n", &m_sol[m_nSol][0], &m_sol[m_nSol][1],
			&m_sol[m_nSol][2], &m_sol[m_nSol][3], &n ) == 4; m_nSol++ )
		{
			p += n;
			while( *p == ';' || *p == ' ' )
				p++;
		}
		pkvd->fHandled = TRUE;
	}
	else
		CBaseEntity::KeyValue( pkvd );
}

void CLCSquad::Spawn( void )
{
	Precache();
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	pev->effects |= EF_NODRAW;
	pev->modelindex = 0;
	m_flTest = LC_BootSwitch( "lcsquadtest" ) ? gpGlobals->time + 3.0f : 0.0f;
	SetThink( &CLCSquad::SquadThink );
	pev->nextthink = gpGlobals->time + 0.2f;
}

void CLCSquad::SquadThink( void )
{
	CBaseEntity *pl = UTIL_PlayerByIndex( 1 );

	pev->nextthink = gpGlobals->time + 0.2f;
	if( m_flTest > 0 && gpGlobals->time >= m_flTest )
		m_spawn.pending = TRUE;
	else if( m_bHaveSpawn && pl && !m_spawn.done && !m_spawn.pending && LC_CueWatch( &m_spawn, pl ))
	{
		UTIL_Remove( this ); // timed out: the squad stays in its template
		return;
	}
	if( !m_spawn.pending )
		return;
	// A probe of the fight with nobody at the controls: the player is put
	// where the first squad a player meets (soldier_set_3) would catch him.
	if( m_flTest > 0 && pl && m_bHaveSpawn && strstr( STRING( pev->targetname ), "set_3" ))
		UTIL_SetOrigin( pl->pev, Vector(( m_spawn.box[0] + m_spawn.box[3] ) * 0.5f,
			( m_spawn.box[1] + m_spawn.box[4] ) * 0.5f, m_spawn.box[2] + 36.0f ));
	for( int i = 0; i < m_nSol; i++ )
	{
		edict_t *e = CREATE_NAMED_ENTITY( MAKE_STRING( "monster_lc_soldier" ));

		if( FNullEnt( e ))
			break;
		e->v.model = pev->model;
		e->v.origin = Vector( m_sol[i][0], m_sol[i][1], m_sol[i][2] );
		e->v.angles = Vector( 0, m_sol[i][3], 0 );
		KeyValueData kvd;
		kvd.szClassName = (char *)"monster_lc_soldier";
		kvd.szKeyName = (char *)"lc_squad";
		kvd.szValue = (char *)STRING( pev->targetname );
		kvd.fHandled = FALSE;
		DispatchKeyValue( e, &kvd );
		DispatchSpawn( e );
	}
	UTIL_Remove( this );
}
