#pragma once

#include "tier1/tier1.h"
#include "vphysics_interface.h"
#include "tier0/valve_minmax_off.h"

#include <memory>
#include <utility>
#include <vector>

class CPhysicsCollisionSet;
class CPhysicsEnvironment;

class CPhysics final : public CTier1AppSystem<IPhysics>
{
public:
	CPhysics();
	~CPhysics();

	void *QueryInterface( const char *pInterfaceName ) override;

	IPhysicsEnvironment *CreateEnvironment() override;
	void DestroyEnvironment( IPhysicsEnvironment *pEnvironment ) override;
	IPhysicsEnvironment *GetActiveEnvironmentByIndex( int index ) override;

	IPhysicsObjectPairHash *CreateObjectPairHash() override;
	void DestroyObjectPairHash( IPhysicsObjectPairHash *pHash ) override;

	IPhysicsCollisionSet *FindOrCreateCollisionSet( uintptr_t id, int maxElementCount ) override;
	IPhysicsCollisionSet *FindCollisionSet( uintptr_t id ) override;
	void DestroyAllCollisionSets() override;

	void UpdateWorldMaterials();

private:
	std::vector<CPhysicsEnvironment *> m_Environments;
	std::vector<std::pair<uintptr_t, std::unique_ptr<CPhysicsCollisionSet>>> m_CollisionSets;
};

extern CPhysics g_Physics;
