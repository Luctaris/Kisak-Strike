#include "physics_controller.h"

#include "physics_environment.h"
#include "physics_object.h"

void CGravityController::Simulate( CPhysicsObject *pObject, float flTimestep )
{
	// CS:GO: objects flagged with SetUseAlternateGravity (client ragdolls) fall with the alternate gravity.
	// That gravity is applied here in full, so it is not handed to Box3D's contact gravity (bWorldGravity = false).
	if ( pObject->UsesAlternateGravity() )
		pObject->ApplyGravity( flTimestep, pObject->GetEnvironment()->GetIVPAlternateGravity(), false );
	else
		pObject->ApplyGravity( flTimestep, pObject->GetEnvironment()->GetIVPGravity(), true );
}

void CDragController::Simulate( CPhysicsObject *pObject, float flTimestep )
{
	pObject->ApplyDrag( flTimestep, pObject->GetEnvironment()->GetAirDensity() );
}
