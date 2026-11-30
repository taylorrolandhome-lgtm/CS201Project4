#ifndef WAITINGROOM_H
#define WAITINGROOM_H

#include <algorithm> // std::shuffle, std::swap
#include <fstream>   // std::ifstream for CSV loading
#include <iomanip>   // std::left, std::setw for aligned table output
#include <iostream>  // std::cout, std::cerr, std::endl
#include <string>    // std::string, std::stoi, std::to_string
#include <vector>    // std::vector
#include <memory>    // std::unique_ptr for owning Patient and Doctor instances
#include <sstream>   // std::stringstream for CSV line parsing
#include <random>    // std::mt19937, std::random_device
#include "patient.h" // Patient class and PatientPrio comparator
#include "doctor.h"  // Doctor class and DoctorPrio comparator
#include "BTree.h"   // Generic B-Tree container

// Raw patient fields parsed from the CSV pool before creating a visit instance
struct PatientData {
	std::string name;
	std::string dob;
	int age;
	int condition;
};

// Manages hospital clock progression, B-Tree queues, doctor shifts, and patient records
class Hospital {
public:
	static const int INITIAL_PATIENTS = 8;      // Patients admitted at hour 0
	static const int ADMISSIONS_PER_HOUR = 2;   // New patients admitted each tick
	static const int SHIFT_LENGTH = 8;          // Hours per doctor shift
	static const int SHIFTS_PER_DAY = 3;        // Total shifts in a 24-hour cycle
	static const int DEGREE = 3;                // B-tree minimum degree (t = 3)
	static const int CRITICAL_WAIT = 5;         // Hours waiting before marked critical

private:
	BTree<Patient*, PatientPrio> waitingRoom; // Priority-ordered B-Tree of waiting patients
	BTree<Doctor*, DoctorPrio> doctors;       // B-Tree storing doctors by priority/key

	std::vector<std::unique_ptr<Patient>> allPatients; // Owns every admitted patient visit
	std::vector<std::unique_ptr<Doctor>> allDoctors;   // Owns all loaded doctor records

	std::vector<PatientData> patientPool; // Template patient records loaded from CSV
	std::vector<size_t> drawOrder;        // Shuffled index order for drawing from patientPool
	size_t drawIndex;                     // Current position within drawOrder
	size_t lastAdmitIndex;                // Index of most recently admitted pool entry

	std::mt19937 rng; // Mersenne Twister pseudo-random number generator
	int hour;         // Current simulation hour (starts at 0)

	int dischargeCount; // Total patients discharged so far
	long totalWaitTime; // Cumulative wait time (in hours) of patients who started treatment

	int started;       // Count of patients assigned to a doctor
	int totalArrivals; // Total patients admitted across the simulation

public:
	// Constructs the hospital simulation with an optional RNG seed and zeroed counters
	explicit Hospital(unsigned seed = std::random_device()()) : waitingRoom(DEGREE), doctors(DEGREE), drawIndex(0), lastAdmitIndex((size_t)-1), rng(seed), hour(0), dischargeCount(0), totalWaitTime(0), started(0), totalArrivals(0) {}

	// Returns the current simulation hour
	int getHour() const { return hour; }

	/*Searches all admitted patients for a matching DOB, 
	Input is patients date of birth, output is a pointer to the matching patient, or nullptr if not found*/
	Patient* searchPatient(const std::string& dob) const{
		for (const auto& patient : allPatients) {
			if (patient->getBirthday() == dob) return patient.get();
		}
		return nullptr;
	}

	// Returns all admitted visit records matching the given date of birth
	std::vector<Patient*> findVisits(const std::string& dob) const {
		std::vector<Patient*> visits;
		for (const auto& patient : allPatients) {
			if (patient->getBirthday() == dob) visits.push_back(patient.get());
		}
		return visits;
	}

	// Prints a formatted table of all visits for a given DOB; returns false if none exist
	bool printPatientRecord(const std::string& dob) const {
		std::vector<Patient*> visits = findVisits(dob);
		if (visits.empty()) return false;
		const Patient* first = visits.front();
		std::cout << "Patient record: " << first->getName() << " (DOB: " << first->getBirthday() << ", age " << first->getAge() << "), " << visits.size() << (visits.size() == 1 ? " visit" : " visits") << "\n";
		std::cout << std::left << std::setw(7) << "Visit" << std::setw(9) << "Arrived" << std::setw(11) << "Condition" << std::setw(14) << "Status" << std::setw(20) << "Doctor" << std::setw(8) << "Waited" << std::setw(9) << "Treated" << std::setw(12) << "Discharged" << std::setw(10) << "Critical" << "\n";
		for (size_t i = 0; i < visits.size(); ++i) {
			const Patient* v = visits[i];
			std::string status;
			int waited;
			// Calculate wait time based on whether treatment has started yet
			if (v->getStartTime() < 0) {
				status = "Waiting";
				waited = hour - v->getArrivalTime();
			}
			else {
				status = (v->getDischargeTime() < 0) ? "In treatment" : "Discharged";
				waited = v->getStartTime() - v->getArrivalTime();
			}
			std::string condition = std::to_string(v->getInitialCondition()) + " -> " + std::to_string(v->getCondition());
			std::cout << std::left << std::setw(7) << (i + 1) << std::setw(9) << v->getArrivalTime() << std::setw(11) << condition << std::setw(14) << status
				<< std::setw(20) << (v->getDoctorName().empty() ? "-" : v->getDoctorName()) << std::setw(8) << (std::to_string(waited) + "h")
				<< std::setw(9) << (std::to_string(v->getTreatmentTime()) + "h") << std::setw(12) << (v->getDischargeTime() < 0 ? "-" : "hour " + std::to_string(v->getDischargeTime()))
				<< std::setw(10) << (v->getIsCritical() ? "Yes" : "No") << "\n";
		}
		return true;
	}

	// Used by the SFML front end to read current waiting patients and doctors
	std::vector<Patient*> getWaitingPatients() const { return waitingRoom.toVector(); }
	std::vector<Doctor*> getAllDoctors() const { return doctors.toVector(); }

	// Maps any simulation hour h onto shift 1..SHIFTS_PER_DAY
	static int shiftAt(int h) {
		return ((h % (SHIFT_LENGTH * SHIFTS_PER_DAY)) / SHIFT_LENGTH) + 1;
	}

	// Loads candidate patient records from a CSV file (name, age, dob, condition)
	bool loadPatients(const std::string& path) {
		std::ifstream in(path.c_str());
		if (!in) return false;
		std::string line;
		std::getline(in, line); // skip header
		while (std::getline(in, line)) {
			std::vector<std::string> f = split(line);
			if (f.size() < 4) continue;
			try {
				PatientData d;
				d.name = f[0];
				d.age = std::stoi(f[1]);
				d.dob = f[2];
				d.condition = std::stoi(f[3]);
				// Clamp initial condition to valid [1, WORST_CONDITION] bounds
				if (d.condition < 1) d.condition = 1;
				if (d.condition > Patient::WORST_CONDITION) d.condition = Patient::WORST_CONDITION;
				patientPool.push_back(d);
			}
			catch (...) {
				std::cerr << "Error parsing patient line: " << line << std::endl;
			}
		}
		return !patientPool.empty();
	}

	// Loads doctor records from a CSV file (name, birthday, skill, shift) into memory and B-Tree
	bool loadDoctors(const std::string& path) {
		std::ifstream in(path.c_str());
		if (!in) return false;
		std::string line;
		std::getline(in, line); // skip header
		while (std::getline(in, line)) {
			std::vector<std::string> f = split(line);
			if (f.size() < 4) continue;
			try {
				int skill = std::stoi(f[2]);
				int shift = std::stoi(f[3]);
				if (shift < 1 || shift > SHIFTS_PER_DAY || skill < 1) continue;
				allDoctors.push_back(std::unique_ptr<Doctor>(new Doctor(f[0], f[1], skill, shift)));
				doctors.insert(allDoctors.back().get());
			}
			catch (...) {
				std::cerr << "Error parsing doctor line: " << line << std::endl;
			}
		}
		return !allDoctors.empty();
	}

	// Opens the hospital at hour 0, admits initial patients, and prints a summary
	void init() {
		std::cout << "Midnight: Hospital opens. Admitting initial " << INITIAL_PATIENTS << " patients\n";
		for (int i = 0; i < INITIAL_PATIENTS; ++i) {
			admit(0);
		}
		printSummary();
	}

	// Advances the simulation by 1 hour: treats active patients, assigns new ones, ages waiting room, and admits arrivals
	void tick() {
		++hour;
		const int currentShift = shiftAt(hour);
		std::cout << "\n[hour " << hour << "] Shift " << currentShift << " begins\n";

		std::vector<Doctor*> allDocs = doctors.toVector();

		// 1. Busy doctors treat their patient for an hour
		for (size_t i = 0; i < allDocs.size(); ++i) {
			Doctor* doc = allDocs[i];
			if (doc->isAvailable()) continue;
			Patient* p = doc->getPatient();
			int prevCondition = p->getCondition();
			doc->hourOfTreatment();
			std::cout << "Doctor " << doc->getName() << " skill " << doc->getSkill() << " treated patient " << p->getName() << " (condition: " << prevCondition << " -> " << p->getCondition() << ")";
			if (doc->getShift() != currentShift) std::cout << " [overtime]";
			std::cout << std::endl;
			// Discharge patient and free doctor once condition reaches 0 or below
			if (p->getCondition() <= 0) {
				p->setDischargeTime(hour);
				doc->released();
				++dischargeCount;
				std::cout << "Patient " << p->getName() << " discharged (waited " << (p->getStartTime() - p->getArrivalTime()) << " hours, treated for " << p->getTreatmentTime() << " hours)";
				if (doc->getShift() != currentShift) std::cout << "; Dr. " << doc->getName() << " goes home";
				std::cout << std::endl;
			}
		}

		// 2. Free doctors on the current shift take the highest priority waiting patients
		for (size_t i = 0; i < allDocs.size(); ++i) {
			Doctor* doc = allDocs[i];
			if (!doc->isAvailable() || doc->getShift() != currentShift) continue;
			Patient* p = nullptr;
			if (!waitingRoom.popFirst(p)) break;
			doc->takePatient(p, hour);
			++started;
			totalWaitTime += (hour - p->getArrivalTime());
			std::cout << "Doctor " << doc->getName() << " skill " << doc->getSkill() << " assigned patient " << p->getName() << " (condition: " << p->getCondition() << ", waited " << (hour - p->getArrivalTime()) << " hours)\n";
		}

		// 3. Everyone still waiting gets worse. Conditions change, so the tree is rebuilt to re-sort it.
		std::vector<Patient*> w = waitingRoom.toVector();
		waitingRoom.clear();
		for (size_t i = 0; i < w.size(); ++i) {
			if (w[i]->updateCondition(hour)) {
				std::cout << "Patient " << w[i]->getName() << " has become critical (condition: " << w[i]->getCondition() << ", waited " << (hour - w[i]->getArrivalTime()) << " hours)\n";
			}
			waitingRoom.insert(w[i]);
		}

		// 4. New arrivals
		for (int i = 0; i < ADMISSIONS_PER_HOUR; ++i) {
			admit(hour);
		}

		printSummary();
	}

	// Prints high-level waiting room, doctor occupancy, discharge, and wait-time metrics
	void printSummary() const {
		std::cout << "Waiting room: " << waitingRoom.size() << " patients, " << busyDoctorCount() << "/" << allDoctors.size() << " doctors busy\n";
		std::cout << "Discharged: " << dischargeCount << " patients, average wait time: " << (started > 0 ? (double)totalWaitTime / started : 0.0) << " hours\n";
	}

	// Prints all currently waiting patients in B-Tree priority order
	void printWaitingRoom() const {
		std::vector<Patient*> w = waitingRoom.toVector();
		std::cout << "Waiting room (priority order):\n";
		std::cout << std::left << std::setw(20) << "Name" << std::setw(12) << "Birthday" << std::setw(6) << "Age" << std::setw(10) << "Condition" << std::setw(10) << "Arrival" << std::setw(10) << "Critical" << "\n";
		for (size_t i = 0; i < w.size(); ++i) {
			std::cout << std::left << std::setw(20) << w[i]->getName() << std::setw(12) << w[i]->getBirthday() << std::setw(6) << w[i]->getAge() << std::setw(10) << w[i]->getCondition() << std::setw(10) << w[i]->getArrivalTime() << std::setw(10) << (w[i]->getIsCritical() ? "Yes" : "No") << "\n";
		}
	}

	// Prints all doctors along with shift, skill, availability, and assigned patient
	void printDoctors() const {
		std::vector<Doctor*> d = doctors.toVector();
		const int currentShift = shiftAt(hour);
		std::cout << "Doctors (current shift: " << currentShift << "):\n";
		// It will only display the doctors' Name, shift, skill, status, and patient
		std::cout << std::left << std::setw(20) << "Name" << std::setw(6) << "Shift" << std::setw(6) << "Skill" << std::setw(10) << "Status" << std::setw(20) << "Patient" << "\n";
		for (size_t i = 0; i < d.size(); ++i) {
			std::cout << std::left << std::setw(20) << d[i]->getName() << std::setw(6) << d[i]->getShift() << std::setw(6) << d[i]->getSkill() << std::setw(10) << (d[i]->isAvailable() ? "Available" : "Busy") << std::setw(20) << (d[i]->isAvailable() ? "None" : d[i]->getPatient()->getName()) << "\n";
		}
	}

	// Prints ASCII structure, size, height, and invariant status for both B-Trees
	void printTrees() const {
		std::cout << "Patient B-tree (t = " << DEGREE << ", height " << waitingRoom.height() << ", " << waitingRoom.size() << " keys)  label = Name:condition@arrival\n";
		waitingRoom.print(std::cout, [](const Patient* p) { return p->getName() + ":" + std::to_string(p->getCondition()) + "@" + std::to_string(p->getArrivalTime()); });
		std::cout << "Invariants: " << (waitingRoom.checkInvariants() ? "OK" : "VIOLATED") << "\n";
		std::cout << "Doctor B-tree (t = " << DEGREE << ", height " << doctors.height() << ", " << doctors.size() << " keys)  label = Name:skill@shift\n";
		doctors.print(std::cout, [](const Doctor* d) { return d->getName() + ":" + std::to_string(d->getSkill()) + "@" + std::to_string(d->getShift()); });
		std::cout << "Invariants: " << (doctors.checkInvariants() ? "OK" : "VIOLATED") << "\n";
	}

	// Prints detailed cumulative simulation statistics at the current hour
	void printStats() const {
		std::cout << "Hospital statistics at hour " << hour << ":\n";
		std::cout << "Patients admitted: " << totalArrivals << "\n";
		std::cout << "Patients currently waiting: " << waitingRoom.size() << "\n";
		std::cout << "Patients currently being treated: " << busyDoctorCount() << "\n";
		std::cout << "Patients discharged: " << dischargeCount << "\n";
		std::cout << "Average wait time before treatment: " << (started > 0 ? (double)totalWaitTime / started : 0.0) << " hours\n";
	}

private:

	// Counts how many doctors are currently treating a patient
	int busyDoctorCount() const {
		int busy = 0;
		for (size_t i = 0; i < allDoctors.size(); ++i) {
			if (!allDoctors[i]->isAvailable()) ++busy;
		}
		return busy;
	}

	// Admits one patient from the shuffled pool at arrivalHour and inserts them into the waiting room B-Tree
	void admit(int arrivalHour) {
		if (drawIndex >= drawOrder.size()) {
			drawOrder.resize(patientPool.size());
			for (size_t i = 0; i < patientPool.size(); ++i) drawOrder[i] = i;
			std::shuffle(drawOrder.begin(), drawOrder.end(), rng);

			// avoid admitting the same patient twice in a row across a reshuffle
			if (patientPool.size() > 1 && lastAdmitIndex != (size_t)-1 && drawOrder[0] == lastAdmitIndex) {
				std::swap(drawOrder[0], drawOrder[1]);
			}
			drawIndex = 0;
		}

		lastAdmitIndex = drawOrder[drawIndex++];
		const PatientData& d = patientPool[lastAdmitIndex];
		allPatients.push_back(std::unique_ptr<Patient>(new Patient(d.name, d.dob, d.age, d.condition, arrivalHour, CRITICAL_WAIT)));
		Patient* p = allPatients.back().get();
		waitingRoom.insert(p);
		++totalArrivals;
		std::cout << "Patient " << p->getName() << " admitted (condition: " << p->getCondition() << ", arrival: " << p->getArrivalTime() << ", critical in: " << p->getCriticalTime() << " hours)\n";
	}

	// Splits a comma-separated line into trimmed field strings
	static std::vector<std::string> split(const std::string& line) {
		std::vector<std::string> out;
		std::stringstream ss(line);
		std::string field;
		while (std::getline(ss, field, ',')) {
			size_t a = field.find_first_not_of(" \t\r\n");
			size_t b = field.find_last_not_of(" \t\r\n");
			out.push_back((a == std::string::npos) ? "" : field.substr(a, b - a + 1));
		}
		return out;
	}

};

#endif // WAITINGROOM_H
