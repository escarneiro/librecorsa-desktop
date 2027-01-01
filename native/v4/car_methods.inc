// The car's methods from upstream's other vehicle files, declared inside `class VehiclePhysics`

// ---- controls.rs
static VehicleInputs sanitizeInputs(const VehicleInputs& i);
void handleEdges(const VehicleInputs& inp);
void paddleShift(std::int8_t dir, const VehicleInputs& inp);
void motorcycleShift(std::int8_t dir, const VehicleInputs& inp);
void selectNeutral();
void selectGear(std::int8_t gear);
bool autoRequestShift(int target);
bool requestShift(int target, bool drum);
void autoShiftFor(double throttle, double brake);
bool autoDownshiftSuits(bool byLanding) const;
bool kickdownWanted(const AutoShiftInput& a) const;
const FlapStretchCache& flapStretchInfo();
void updateDrs(const VehicleInputs& inp, double dt, const VehicleEnv& env);
bool flapBarred(const LapWindow& w, double p, bool dryEnough) const;

// ---- reset.rs
std::pair<double, double> roadAttitude(double x, double z, double yawRad, double groundY, GroundHit& hit,
                                       Ground& ground) const;

// ---- body_ground.rs
std::array<Vec3, kBodyPoints> v4BodyCorners() const;
std::pair<Vec3, Vec3> v4Impulse(const Vec3& r, const Vec3& j) const;
double v4MassAlong(const Vec3& r, const Vec3& d, double soft) const;
void v4Push(const Vec3& r, const Vec3& j);
void v4BodyOnRoad(double h, Ground& ground);
void v4UndersideOnRoad(double h, Ground& ground);
double v4OverWheelsRoad(const Vec3& p, std::size_t i) const;
void v4SunkPlank(double h, Ground& ground);
void v4HoldTouches(std::span<BodyTouch> touches);

// ---- thermal.rs
void updateThermal(double dt);
void updateThermalV4Corner(std::size_t i, double dt, double carSpeedMs);
void stepCoolant(double dt);
double coolantDerate() const;

// ---- aero.rs
OpenFlaps openFlaps() const;
Vec3 bodyPoint(double x, double y, double z) const;
std::pair<double, Vec3a> axleClearance(double y, double z, std::size_t l, std::size_t r) const;
std::pair<double, double> roadRelativePitchRollRad() const;
AeroWakeState carWake() const;
CoolingAero coolingAero() const;
void applyAeroSideForce(const Vec3& air);
void addSideForce(double sideN, double z);
std::pair<double, double> addSidePastEdge(double yaw, double edgeSideN, double edgeDragN, double dragN);
Vec3 airVelocity() const;
bool applyMapSidePastEdge(const Vec3& air, double edgeDragShare);
void applyMapAero(double h);
void applyAeroV4(double h);
std::optional<GroundHit> plankRefHit(std::size_t r, double x, double z) const;
void storePlankRef(std::size_t r, bool found, double x, double z, const GroundHit& hit);
void applyPlankContact(double h, bool firstOfStep, Ground& ground);
void probePlankOutline(double dt, Ground& ground);
void logPlankClearance(std::size_t k, double clearanceM);
void logPlankContact(std::size_t k, double fn, double workJ, double h);
void takePlankContact(PlankContactTelemetry& into, double rigUpM);
void applyWearingPlank(double h, bool firstOfStep, Ground& ground);

// ---- contact.rs
bool queryContactPatchOf(std::size_t i, Ground& ground);
void climbStep(std::size_t i, double h);
double sunkMostM(std::size_t i, double r0) const;
bool raiseSunkGround(std::size_t i, double r0, double h);
void applyWallContacts(const WallQuery* walls, Ground& ground);
void outlineEdges(const Quat& q, std::span<double> out) const;
std::optional<Vec3> wallRoadUp(Ground& ground) const;
void wallPush(double nx, double nz, double dist, const std::optional<Vec3>& road);
double wallImpulse(Vec3 r, double nx, double nz, const std::optional<Vec3>& road);

// ---- substep.rs
void substep(double h, const VehicleInputs& inp, bool queryGround, double probeDt, bool firstOfStep, Ground& ground,
             const WallQuery* walls, const std::function<double(double)>& ersBrakeAheadAt);
void buildV4Suspension();
std::optional<Vec3> v4RoadNormal() const;
void v4StepHubs(double h, bool twisting, const std::array<std::array<double, 3>, 4>& loads,
                const std::array<double, 4>& strutScales);
bool v4Envelope(std::size_t i, Ground& ground);
bool aiEdgeNear(std::size_t i, Ground& ground, double probeY);

// ---- drivetrain.rs
double totalRatio() const;
double roadRpm(int g, std::optional<double> speedMs) const;
double drivenOmega() const;
bool v4DogBox() const;
double v4UpshiftShare() const;
int gearForSpeed(double speedMs) const;
double mgukGearClipFraction() const;
double deliveryInput(DeliveryInput input, const VehicleInputs& inp, double speedKmh, double rpmNow) const;
double deliveryShare(std::span<const DeliveryStage> control, std::span<const Lut> stageLuts, std::span<double> filter,
                     const VehicleInputs& inp, double speedKmh, double rpmNow, double h) const;
double ersRechargeLimitJ() const;
double lapRechargeLimitJ() const;
double ersBigCutW(const F1EnergyCircuit& c, double lapS) const;
bool ersResetSector(const F1EnergyCircuit& c, double lapS) const;
double ersBrakeAheadM(const std::function<double(double)>& at) const;
double superclipRoomJ() const;
void solveDrivetrain(double h, const VehicleInputs& inp, const std::array<double, 4>& tyreTorque,
                     const std::array<double, 4>& rimDamping, const std::function<double(double)>& brakeAhead);
double autoClutchRpm(double rpmNow) const;
void solveDrivelineV4(double h, double ratio, double clutchCap, double tEng, const std::array<double, 4>& tyreTorque,
                      const std::array<double, 4>& wW, const std::array<double, 4>& iw, std::array<double, 2> coeff);
