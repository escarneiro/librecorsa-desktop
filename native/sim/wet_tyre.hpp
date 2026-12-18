#pragma once

/// What water on the road does to a tyre (the web's `wet-tyres.ts`). A film of water lubricates the contact.
/// Deeper water has to be cleared by the tread, or the tyre rides up on it and aquaplanes. Depths are in mm,
/// speeds in m/s; `wetness` goes from 0, dry, to 1, and `wear` from 0, new, to 1.
namespace lcd {

/// How a tyre copes with water. The defaults are a slick's.
struct WetTraits {
    /// Of a slick's grip on a dry road. The tyre's friction has it already.
    double dryGrip = 1.0;
    /// Grip on a fully wet road without standing water, of its own in the dry
    double wetGrip = 0.54;
    /// Water that the tread clears at 200 km/h
    double clears = 0.42;
    /// When new; 0 for a slick
    double treadDepth = 0.0;
    /// Of the temperatures it works at, from the slick's (°C)
    double temperatureShift = 0.0;
    /// Times the wear and heat on a dry road
    double dryWear = 1.0;
    double dryHeat = 1.0;
    /// Times the wear on a fully wet road
    double wetWear = 0.5;
};

double wetness(double water);

/// Of its grip without water. `severity` is the realism setting: 1 for all of the effect.
double wetGrip(const WetTraits& tyre, double water, double speed, double severity, double wear);
/// Times the grip, for rubber that water keeps away from the temperature it works at. 1 on a dry road.
double wetRubberGrip(const WetTraits& tyre, double surfaceTemperature, double slidingSpeed, double load,
                     double wetness);
/// Times the pneumatic trail: the steering goes light before the tyre aquaplanes
double wetTrail(const WetTraits& tyre, double water, double speed, double wear);
/// Times the relaxation length
double wetRelaxation(double load, double referenceLoad, double wetness);
/// From pushing standing water aside (N)
double waterDrag(double water, double speed, double tyreWidth, double load);
/// Times a surface's grip, where `wetFriction` is its share of wet asphalt's
double wetSurfaceGrip(double wetFriction, double wetness, double severity);

double wetWear(const WetTraits& tyre, double wetness);
double wetHeat(const WetTraits& tyre, double wetness);
/// More cooling of the tread by the road, of the sidewall by spray, and of the rim (W/K)
double wetRoadCooling(double wetness, double speed);
double wetAirCooling(double wetness, double speed);
double wetRimCooling(double wetness, double speed);

} // namespace lcd
