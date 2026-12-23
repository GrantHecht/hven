// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// known_answers_recorded.h -- six unbounded linear problems with dependent rows, for which a
// simulation of the simplex method in double, with ratio tests that count every side however small
// its rate, came to an end that it took for a minimizer: at a point near 1e16, with a basis that is
// singular but for a rounding. The simulation was no program of this library. The numbers are
// written as they were, bit by bit.
//
// The point 0 is feasible. The rays are exact; some need more digits than a double has, so each is
// the sum of the vectors given for it.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include "qp/support/known_answers.h"

namespace hven::known_answers {

inline constexpr int kRecorded = 6;

/// The problem with this number, 0 to kRecorded - 1.
/// @throws std::out_of_range without such a number
/// @throws std::logic_error if its certificate is no proof
inline Problem recorded_problem(int number) {
    struct Data {
        Dense a;
        std::vector<Sides> sides;
        std::vector<Sides> box;
        Values cost;
        Dense ray; // the sum of these
    };
    static const std::vector<Data> kData{
        {{{5.0, -3.0, 5.0, 1.0},
          {2.0, 5.0, 0.0, 1.0},
          {1.0, 1.0, 2.0, 5.0},
          {21.0, 6.0, 15.0, 6.0},
          {0x1.199999999999ap1, 0x1.4p1, 4.0, 0x1.4333333333333p3}},
         {{-kInf, 0x1.199999999999ap0},
          {-0x1.2333333333333p3, 2.0},
          {-0x1.1cccccccccccdp3, 0x1.acccccccccccdp2},
          {-kInf, 0x1.299999999999ap3},
          {-kInf, 0x1.d333333333333p3}},
         {{0.0, kInf}, {-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}},
         {-3.0, 2.0, 2.0, -1.0},
         {{2.0, -1.0, -3.0, 1.0}}},
        {{{-0x1.599999999999ap1, 0x1.999999999999ap-1, -0x1.999999999999ap-2, -0x1.4cccccccccccdp1,
           -0x1.999999999999ap0, 0x1.0cccccccccccdp1},
          {0x1.4cccccccccccdp1, 0x1.4cccccccccccdp0, -0x1.4cccccccccccdp0, 2.0, 0x1.999999999999ap0,
           -0x1.199999999999ap1},
          {-0x1.999999999999ap-1, 0x1.e666666666666p0, 0x1.ccccccccccccdp-1, 0x1.ccccccccccccdp0,
           -2.0, -0x1.3333333333333p-1},
          {0x1.e1eb851eb852p2, 0x1.fd70a3d70a3d8p1, -0x1.f851eb851eb86p1, 0x1.6f5c28f5c28f6p2,
           0x1.28f5c28f5c29p2, -0x1.98f5c28f5c29p2},
          {-0x1.a8f5c28f5c28fp-1, 0x1.68f5c28f5c28fp0, 0x1.2e147ae147ae1p-1, 1.0,
           -0x1.8f5c28f5c28f6p0, -0x1.ae147ae147aep-3}},
         {{-0x1.d333333333333p2, 0x1.8cccccccccccdp1},
          {-4.0, 0x1.3333333333333p2},
          {-kInf, 0x1.d333333333333p2},
          {-kInf, 0x1.d6b851eb851ebp3},
          {-kInf, 0x1.9ae147ae147aep2}},
         {{-kInf, kInf}, {-kInf, kInf}, {0.0, kInf}, {0.0, kInf}, {0.0, kInf}, {0.0, kInf}},
         {-0x1.3333333333333p-2, -0x1.4p1, -0x1.3333333333333p1, 1.0, 0x1.6666666666666p1,
          0x1.3333333333333p0},
         {{-0x1.b54af4f0d844dp157, 0x1.b39a6b50b0f28p158, 0x1.0e240b780346ep159, 0.0,
           0x1.58f9a6b50b0f3p159, 0x1.6b0d844d013a9p157},
          {-0x1.86bb98c7e2824p104, 0x1.2ff487fcb923ap105, 0x1.5977318fc5048p105, 0.0,
           0x1.cfcd35a858794p103, 0x1.bb367a0f9096bp104},
          {-0x1.0c7e28240b78p49, 0x1.5f837b4a2339cp51, 0x1.54af4f0d844dp51, 0.0,
           0x1.07e90ff972474p50, 0x1.a31f8a0902dep51}}},
        {{{-0x1.aca389cbe711ep0, -0x1.d297a54c88238p0, -0x1.8bf1630dbb6c8p-2, 0x1.70fcfb6bdce78p0,
           -0x1.183e1d1009e36p0},
          {0x1.d53f799360b86p0, -0x1.747d63dea8dcap0, 0x1.7e761c6fff2cp0, -0x1.90a82372ca68p-5,
           -0x1.4167f38ce1p-5},
          {-0x1.ff1c6de7475fp-2, -0x1.8a95a9fbdeb94p0, -0x1.27f52dcd533cp-2, -0x1.b4eefb4a7b954p-1,
           0x1.8f8eab28eb494p0},
          {-0x1.169d7ff7bc987p1, -0x1.2f48f83e8bb0bp1, -0x1.015ce6c8ed068p-1, 0x1.dfaf46d905936p0,
           -0x1.6c50bf61a6746p0},
          {-0x1.d8c718dc5537ep0, -0x1.6cfda3a2946b6p2, -0x1.11c2ca5decfdep0, -0x1.9429dba4e583ap1,
           0x1.71972b1f733d6p2}},
         {{-kInf, 0x1.199999999999ap1},
          {-kInf, 0x1.1333333333333p2},
          {-0x1.f333333333333p1, 1.0},
          {-kInf, 0x1.ee147ae147ae2p1},
          {-kInf, 0x1.d99999999999ap1}},
         {{0.0, kInf}, {-kInf, kInf}, {0.0, kInf}, {0.0, kInf}, {-kInf, kInf}},
         {-0x1.b81f7ed73d6f4p0, -0x1.5a46d1c874e84p-1, -0x1.139453fd37a0cp-1, 0x1.3ce23feea3534p0,
          -0x1.632630ce18528p-2},
         {{0x1.fd33ab9eap41, 0x1.98e38b1f6c4cp46, 0.0, 0.0, 0x1.98e38b1f6c4cp46}}},
        {{{0x1.8p0, -0x1.3333333333333p-2, 0x1p-1, 0x1.e666666666666p0, -0x1.999999999999ap-3,
           -0x1.4cccccccccccdp0},
          {0x1.3333333333333p0, -0x1.ccccccccccccdp0, -0x1p-1, 0x1.4cccccccccccdp1, -0x1p-1,
           0x1.6666666666666p0},
          {9.0, -0x1.cccccccccccccp0, 3.0, 0x1.6ccccccccccccp3, -0x1.3333333333334p0,
           -0x1.f333333333334p2},
          {0x1.599999999999ap1, -0x1.0cccccccccccdp1, 0.0, 0x1.2p2, -0x1.6666666666666p-1,
           0x1.999999999999p-4}},
         {{-1.0, 0x1.1p3}, {-0x1.2cccccccccccdp2, 3.0}, {-kInf, 52.0}, {-kInf, 0x1.9p3}},
         {{0.0, kInf}, {-kInf, kInf}, {-kInf, kInf}, {0.0, kInf}, {0.0, kInf}, {0.0, kInf}},
         {-0x1.199999999999ap1, -0x1.199999999999ap1, 0x1.b333333333333p0, 0x1.999999999999ap-3,
          2.0, 0x1.3333333333333p0},
         {{0x1.2p102, 0x1.2p104, -0x1.85c28f5c28f5cp104, 0x1.6cccccccccccdp102, 0.0, 0.0},
          {0.0, 0.0, -0x1.6b851eb851eb8p49, 0.0, 0.0, 0.0}}},
        {{{0x1.4c2c3191d6758p0, 0x1.a376618262dd8p-2, -0x1.2765494f16e86p0, -0x1.e5a9ddae7c188p-1,
           0x1.223d0ede20308p-2},
          {-0x1.8bf88a4269b8p-3, 0x1.f7f44a1d2c22cp-1, 0x1.9196d590a3de8p-1, -0x1.ddb15eeba6bbep0,
           -0x1.4c0aa6eedffdcp-1},
          {0x1.553150e91a83cp0, 0x1.0519cbd33947cp0, -0x1.2a73d56b4f6ap-3, -0x1.b3be345017d8ep0,
           -0x1.2fb673d9a6108p0},
          {-0x1.fc8c8a8f9df74p0, 0x1.f3c5df7879adep0, -0x1.f2dcb33f83e1cp-1, 0x1.eefe36cf530bap0,
           -0x1.ebaa5c9770134p0},
          {-0x1.8c2ccbbccccdep0, -0x1.61e5752500638p-1, 0x1.6e8866cc2f4d8p0, 0x1.39255424de326p0,
           -0x1.6445b6cd3263p-2},
          {-0x1.28fa67b1cf4ap-1, 0x1.79f73795e11a1p1, 0x1.2d31202c7ae6ep1, -0x1.66450730bd0cep2,
           -0x1.f20ffa664ffcap0},
          {-0x1.dd63c5a534934p-2, 0x1.40d63e28678dp-1, -0x1.a179bc128b7ep-2, 0x1.f0dbe23c4ad5ep-2,
           -0x1.187cc39c8e6f8p-1}},
         {{-0x1.0cccccccccccdp2, 0x1.999999999999ap-3},
          {-0x1.ccccccccccccdp0, 0x1.e666666666666p1},
          {-kInf, 0x1.a666666666666p1},
          {-kInf, 0x1.1333333333333p3},
          {-kInf, 0x1.6666666666666p2},
          {-kInf, 0x1.6ccccccccccccp3},
          {-kInf, 0x1.cccccccccccccp1}},
         {{0.0, kInf}, {0.0, kInf}, {-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}},
         {-0x1.adf5cf0ee802cp0, 0x1.b84c1732a479p-1, 0x1.db47ad1b6a8e4p-1, -0x1.6390126d7914ap0,
          -0x1.9bd45c5e2ab88p-2},
         {{0x1.739c17c880fb4p149, 0x1.25b7c6b3df23fp148, 0x1.61eac63a603b4p150, 0.0,
           0x1.e4195e7209b75p150},
          {0x1.55e3ff200a3f1p96, 0x1.a59c7661c12dbp95, 0x1.2b06a9ad7e141p95, 0.0,
           0x1.491b6868c3c05p96},
          {0x1.d278df9e4e8p43, 0x1.c31d511042cp42, 0x1.85c18322eap42, 0.0, 0x1.712809cabep39}}},
        {{{-0x1.e40b7a194a718p-1, -0x1.6e6f5d1f17646p0, 0x1.53abc8673458p0, 0x1.a777672cda67p-2,
           0x1.fd51a37b74cfcp0, 0x1.7e645cfa9ed4p-3, 0x1.9e5be2bb9dc4ep0},
          {0x1.6073408d2398ap0, -0x1.31ff53a7ac138p-2, 0x1.f963efb3945d2p0, 0x1.79c35f62c7be6p0,
           -0x1.5f8c62d41e53ep0, 0x1.f0cfe7b6a242p-1, -0x1.264ca37c54ffp-1},
          {-0x1.11bfcac5c41fap0, 0x1.27c16a82f4df8p-1, -0x1.dd876f7f8f06ap0, 0x1.ac319a343b622p0,
           -0x1.4c773e87643c4p0, 0x1.185e7618090d2p0, 0x1.50018c5d6a87ap0},
          {-0x1.78b898e9a809ep1, -0x1.0f211ae8e1aeep2, 0x1.e5a14d6e075d4p1, 0x1.686b5000768a4p0,
           0x1.75ad72a601e72p2, 0x1.56de2a272c21ap-1, 0x1.3f2b5a5bd8fd7p2},
          {0x1.22c57ba7a3c46p2, -0x1.f8e54a07dbedp-1, 0x1.a0f2728dc0ccep2, 0x1.37a79517e4c9dp2,
           -0x1.220704bbcc386p2, 0x1.99deb8c379101p1, -0x1.e5980dc0590b2p0}},
         {{-0x1.2666666666666p3, 0x1.7333333333333p2},
          {-0x1.f333333333333p1, 0x1.2cccccccccccdp3},
          {-kInf, 2.0},
          {-kInf, 0x1.1999999999999p4},
          {-kInf, 0x1.f051eb851eb86p4}},
         {{0.0, kInf},
          {0.0, kInf},
          {0.0, kInf},
          {0.0, kInf},
          {-kInf, kInf},
          {0.0, kInf},
          {-kInf, kInf}},
         {-0x1.6bd57d2801454p0, -0x1.bd1366947d17p-3, 0x1.497209bfea26p-4, 0x1.e2b860e81f8d8p-2,
          -0x1.d14d7d481c63p-1, -0x1.0fc10a99f9e9p-3, -0x1.c2e083e4269f4p-1},
         {{0.0, 0x1.42482cf54f7c2p153, 0x1.17e81c9d7575dp151, 0x1.0287a8a529c21p152,
           0x1.6a256c6487514p152, 0.0, -0x1.bf3e47124b548p149},
          {0.0, 0x1.5110b59ee3989p100, 0x1.87b329fcf58fcp94, 0x1.92d633bf02e5fp98,
           0x1.d803a0ec69b92p99, 0.0, -0x1.826b9678d1e9bp95},
          {0.0, 0x1.5c389b1bbe84p47, 0x1.2a71cb1f65p40, 0x1.ca602ad8198p45, 0x1.ee19d1ba851p44, 0.0,
           -0x1.758c5621p35}}},
    };
    const Data &data = kData.at(static_cast<std::size_t>(number));
    Problem p;
    p.family = Family::kRecorded;
    p.truth = Truth::kUnbounded;
    p.number = number;
    p.a = data.a;
    p.sides = data.sides;
    p.box = data.box;
    p.cost = data.cost;
    p.point.assign(p.cost.size(), 0.0);
    p.ray = data.ray.front();
    p.ray_rest.assign(data.ray.begin() + 1, data.ray.end());
    if (const Known known = check_certificate(p); !known.defect.empty()) {
        throw std::logic_error("known answers: recorded " + std::to_string(number) + ": " +
                               known.defect);
    }
    return p;
}

} // namespace hven::known_answers
