/*Lindsay Etheridge, Taylor Roland, Rocket Jauriqui

Prof. Yessick
TA Lucas Hasting

This is a hospital simulation made in C++, implementing B Trees to manage patients of differing and changing conditions, having doctors treat them
and then leaving the b tree, to be added automatically and randomly on a 24 hour clock, which can be manually stepped through.
Sources:
https://www.geeksforgeeks.org/cpp/b-tree-implementation-in-cpp/
https://www.sanfoundry.com/cpp-program-implement-b-tree/ Claude AI*/

#include <iostream> // Standard I/O streams (std::cout, std::cerr, std::cin)
#include <sstream>  // String stream parsing for command-line inputs
#include <string>   // std::string utilities
#include "visual.h"               // SFML visualization entry point (runVisualization)
#include "waitingRoom.h"          // Core Hospital simulation and B-Tree logic
#include "patientSearchHistory.h" // Stack-based patient search history tracker

// Prints all supported interactive terminal commands to standard output
static void printHelp() {
    std::cout << "\nCommands:\n"
        << "  t         advance the clock by 1 hour\n"
        << "  n <k>     advance the clock by k hours\n"
        << "  w         show the waiting room (patient B-tree in priority order)\n"
        << "  d         show the doctors and what they are doing\n"
        << "  b         draw both B-trees and check their invariants\n"
        << "  s         show statistics\n"
        << "  p <DOB>   search for a patient by date of birth\n"
        << "  r         show the patient search history\n"
        << "  v         open the SFML visualization\n"
        << "  h         show this help\n"
        << "  q         quit\n";
}

int main(int argc, char* argv[]) {
    // Resolve optional file paths for patient/doctor CSVs and RNG seed
    std::string patientsPath = (argc > 1) ? argv[1] : "patients.csv";
    std::string doctorsPath = (argc > 2) ? argv[2] : "doctors.csv";
    unsigned seed = (argc > 3) ? (unsigned)std::stoul(argv[3]) : std::random_device()();

    // Initialize simulation state and search history stack
    Hospital hospital(seed);
    PatientSearchHistory searchHistory;

    // Load initial patient dataset from CSV
    if (!hospital.loadPatients(patientsPath)) {
        std::cerr << "Could not read patients from '" << patientsPath
            << "'. Put patients.csv next to the program (or pass its path as the first argument).\n";
        return 1;
    }
    // Load initial doctor dataset from CSV
    if (!hospital.loadDoctors(doctorsPath)) {
        std::cerr << "Could not read doctors from '" << doctorsPath
            << "'. Put doctors.csv next to the program (or pass its path as the second argument).\n";
        return 1;
    }

    // Seed initial waiting room and doctor assignments, then display command menu
    hospital.init();
    printHelp();

    // Main interactive command loop
    std::string line;
    while (true) {
        std::cout << "\n[hour " << hospital.getHour() << "] > ";
        if (!std::getline(std::cin, line)) break; // Exit cleanly on EOF/stream close

        // Extract the leading command token
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        if (cmd.empty()) continue;

        if (cmd == "t") {
            // Advance simulation by one hour
            hospital.tick();
        }
        else if (cmd == "n") {
            // Advance simulation by k hours (must be >= 1)
            int k = 0;
            if (!(in >> k) || k < 1) {
                std::cout << "Usage: n <number of hours>\n";
                continue;
            }
            for (int i = 0; i < k; ++i) hospital.tick();
        }
        else if (cmd == "w") {
            // Print current waiting room patients in B-Tree priority order
            hospital.printWaitingRoom();
        }
        else if (cmd == "d") {
            // Print doctor shifts, skill levels, and active patients
            hospital.printDoctors();
        }
        else if (cmd == "b") {
            // Render text representations and verify B-Tree structural invariants
            hospital.printTrees();
        }
        else if (cmd == "s") {
            // Display aggregate simulation statistics
            hospital.printStats();
        }
        else if (cmd == "p") {
            // Look up a patient by date of birth and record found matches in history
            std::string dob;
            if (!(in >> dob)) {
                std::cout << "Usage: p <date of birth>\n";
                continue;
            }
            Patient* patient = hospital.searchPatient(dob);
            if (patient!= nullptr) {
                hospital.printPatientRecord(dob);
                // Push matched patient onto the search history stack (most recent on top)
                searchHistory.pushSearch(patient->getName() + " (DOB: " + patient->getBirthday() + ")"
                );
            }
            else {
                std::cout << "Patient not found: " << dob << "\n";          
            }
        }
        else if (cmd == "r") {
            // Display recent patient searches without mutating the underlying stack
            searchHistory.printHistory();
        }
        else if (cmd == "v") {
            // Launch interactive SFML graphical view
            runVisualization(hospital);
        }   
        else if (cmd == "h") {
            // Reprint available commands
            printHelp();
        }
        else if (cmd == "q") {
            // Terminate the command loop
            break;
        }
        else {
            std::cout << "Unknown command '" << cmd << "'. Type h for help.\n";
        }
    }
    return 0;
}
