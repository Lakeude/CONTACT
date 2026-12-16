// CONTACT - ContactSystems: the equipment a rifleman wears, built from code and bolted to the body's bones.
//
// Each kit is modelled around its own origin (+X forward, +Z up, centimetres). AContactSoldier::DressBody places it relative to a bone.
// Sizes follow real kit: a combat helmet shell is about 27 cm long and 22 cm wide; a plate carrier front panel is about 25 x 30 cm;
// a patrol pack is about 30 x 45 x 20 cm.

#include "ContactMeshKit.h"

namespace ContactModels
{
	FContactMeshKit BuildHelmet()
	{
		FContactMeshKit K;
		FContactMeshSection& Shell = K.Section(TEXT("Fabric"));
		// The shell: a dome, longer than it is wide, with its lower edge cut flat.
		Shell.AddBlob(FTransform(FVector(0.0, 0.0, 2.0)), FVector(13.5, 11.0, 11.5), 14, 28, 0.f, 1, 0.55f);
		// A slightly raised rim at the front and a cut-away over the ears are what separate a combat helmet from a bowl.
		Shell.AddProfile(FTransform(FVector(6.0, 0.0, -3.0)), -1.0, 5.0, 10.6, 3.2, 10.6, 3.2, 3.0, 20, true);
		FContactMeshSection& Metal = K.Section(TEXT("GunMetal"));
		Metal.AddBox(FTransform(FVector(12.6, 0.0, 6.0)), FVector(1.4, 3.4, 2.4));      // night-vision shroud mount
		Metal.AddBox(FTransform(FVector(-1.0, 10.8, 1.5)), FVector(7.0, 0.9, 1.1));     // side accessory rails
		Metal.AddBox(FTransform(FVector(-1.0, -10.8, 1.5)), FVector(7.0, 0.9, 1.1));
		FContactMeshSection& Strap = K.Section(TEXT("Rubber"));
		Strap.AddBox(FTransform(FVector(-12.0, 0.0, -4.5)), FVector(1.6, 7.5, 2.6));    // rear stabiliser pad
		return K;
	}

	FContactMeshKit BuildPlateCarrier()
	{
		FContactMeshKit K;
		FContactMeshSection& Cloth = K.Section(TEXT("Fabric"));
		Cloth.AddBox(FTransform(FVector(11.0, 0.0, 0.0)), FVector(2.6, 14.5, 16.5));      // front panel
		Cloth.AddBox(FTransform(FVector(-11.0, 0.0, 0.0)), FVector(2.6, 14.5, 16.5));     // back panel
		Cloth.AddBox(FTransform(FVector(0.0, 15.2, -4.0)), FVector(11.0, 2.2, 11.0));     // side panels (cummerbund)
		Cloth.AddBox(FTransform(FVector(0.0, -15.2, -4.0)), FVector(11.0, 2.2, 11.0));
		Cloth.AddBox(FTransform(FVector(0.0, 9.0, 17.2)), FVector(11.5, 3.6, 1.3));       // shoulder straps
		Cloth.AddBox(FTransform(FVector(0.0, -9.0, 17.2)), FVector(11.5, 3.6, 1.3));
		FContactMeshSection& Pouch = K.Section(TEXT("Polymer"));
		for (int32 i = 0; i < 3; ++i)                                                       // three rifle magazine pouches
		{
			Pouch.AddBox(FTransform(FVector(14.4, -7.0 + 7.0 * i, -6.0)), FVector(2.0, 3.0, 5.2));
		}
		Pouch.AddBox(FTransform(FVector(14.0, 0.0, 9.0)), FVector(1.4, 8.0, 3.0));          // admin panel
		Pouch.AddBox(FTransform(FVector(0.0, 17.8, -2.0)), FVector(4.5, 2.0, 6.0));          // radio pouch, left side of the body
		FContactMeshSection& Plate = K.Section(TEXT("Rubber"));
		Plate.AddBox(FTransform(FVector(13.6, 0.0, 0.5)), FVector(0.5, 11.5, 13.0));        // the plate's face, visible as a darker panel
		return K;
	}

	FContactMeshKit BuildPatrolPack()
	{
		FContactMeshKit K;
		FContactMeshSection& Cloth = K.Section(TEXT("Fabric"));
		Cloth.AddProfile(FTransform(FVector(0.0, 0.0, 0.0)), -9.0, 9.0, 13.0, 21.0, 13.0, 21.0, 4.0, 20, true);   // main compartment
		Cloth.AddBox(FTransform(FVector(-5.0, 0.0, 22.0)), FVector(7.0, 12.0, 2.5));                             // lid
		Cloth.AddBox(FTransform(FVector(-11.0, 0.0, -4.0)), FVector(2.5, 10.5, 9.0));                            // front pocket (faces away from the body)
		FContactMeshSection& Roll = K.Section(TEXT("Fabric"));
		Roll.AddCylinder(FTransform(FRotator(0.f, 90.f, 0.f), FVector(-2.0, 0.0, -23.0)), -12.5, 12.5, 5.0, 5.0, 20, true);   // sleeping mat roll
		FContactMeshSection& Strap = K.Section(TEXT("Rubber"));
		Strap.AddBox(FTransform(FVector(0.0, 9.5, 18.0)), FVector(9.0, 2.0, 0.6));
		Strap.AddBox(FTransform(FVector(0.0, -9.5, 18.0)), FVector(9.0, 2.0, 0.6));
		return K;
	}

	FContactMeshKit BuildUtilityBelt()
	{
		FContactMeshKit K;
		FContactMeshSection& Cloth = K.Section(TEXT("Fabric"));
		// The belt: an elliptical band around the hips (open ring, so it never hides the body from inside).
		Cloth.AddProfile(FTransform(FRotator(90.f, 0.f, 0.f), FVector(0.0, 0.0, 0.0)), -3.0, 3.0, 18.2, 12.4, 18.2, 12.4, 2.4, 28, false);
		FContactMeshSection& Gear = K.Section(TEXT("Polymer"));
		Gear.AddBox(FTransform(FVector(2.0, 19.0, -9.0)), FVector(3.6, 2.0, 8.5));          // pistol holster, right hip
		Gear.AddBox(FTransform(FVector(6.5, -14.0, -1.5)), FVector(2.4, 3.0, 5.0));         // utility pouch, left front
		Gear.AddBox(FTransform(FVector(-11.5, 6.0, -1.0)), FVector(2.6, 5.0, 4.0));         // back pouch
		return K;
	}

	FContactMeshKit BuildKneePad()
	{
		FContactMeshKit K;
		FContactMeshSection& Pad = K.Section(TEXT("Rubber"));
		Pad.AddBox(FTransform(FVector(0.0, 0.0, 0.0)), FVector(2.4, 5.0, 6.0));
		FContactMeshSection& Cap = K.Section(TEXT("Polymer"));
		Cap.AddBox(FTransform(FVector(2.6, 0.0, 0.0)), FVector(0.8, 4.0, 5.0));
		return K;
	}
}
