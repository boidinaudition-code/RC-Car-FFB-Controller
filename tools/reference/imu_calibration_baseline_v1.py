#!/usr/bin/env python3
"""Synthetic checks of IMU baseline arithmetic, not firmware or HIL."""

import itertools
import math
import unittest
from fractions import Fraction

G = 9.80665
RAD = math.pi / 180
Z = (0, 0, G)
ZERO = (0, 0, 0)


def distance(a, b):
    return math.hypot(*(x - y for x, y in zip(a, b)))


def mean(vectors):
    return tuple(math.fsum(axis) / len(vectors) for axis in zip(*vectors))


def static(accel, gyro):
    return (all(G - .5 <= math.hypot(*a) <= G + .5 for a in accel)
            and all(math.hypot(*w) <= 5 * RAD for w in gyro)
            and max(distance(a, mean(accel)) for a in accel) <= .25
            and max(distance(w, mean(gyro)) for w in gyro) <= RAD)


def in_cone(vector, axis, sign):
    length = math.hypot(*vector)
    return length > 0 and sign * vector[axis] / length >= math.cos(10 * RAD)


def candidates(faces):
    matches = []
    for perm in itertools.permutations(range(3)):
        parity = (-1) ** sum(a > b for a, b in itertools.combinations(perm, 2))
        for signs in itertools.product((-1, 1), repeat=3):
            if parity * math.prod(signs) != 1:
                continue
            if all(in_cone(v, axis, sign) for v, axis, sign in (
                (tuple(signs[i] * raw[perm[i]] for i in range(3)), axis, sign)
                for raw, axis, sign in faces
            )):
                matches.append((perm, signs))
    return matches


def window(ticks):
    # Ideal-clock fixture: ticks are exact multiples of 1/208 s.
    return ticks[-1] - ticks[0] == 624 and all(b == a + 1 for a, b in zip(ticks, ticks[1:]))


def gyro_check(estimate_t, check_t, estimate, check):
    return (window(estimate_t) and window(check_t) and estimate_t[-1] < check_t[0]
            and all(distance(w, mean(estimate)) < RAD for w in check))


def yaw_limits(duration, yaw, transverse, reverse, min_rate):
    return (all(map(math.isfinite, (duration, yaw, transverse, reverse, min_rate)))
            and .5 <= duration <= 4 and 30 * RAD <= yaw <= 90 * RAD
            and transverse <= min(10 * RAD, yaw / 4)
            and reverse < RAD and min_rate > -RAD)


def yaw(samples):
    if len(samples) < 2 or not all(math.isfinite(v) for row in samples for v in row):
        return False
    dt = [b[0] - a[0] for a, b in zip(samples, samples[1:])]
    if not all(.003 <= d < .015 for d in dt):
        return False

    def integrate(values):
        return math.fsum(d * (a + b) / 2 for d, a, b in zip(dt, values, values[1:]))

    z = [row[3] for row in samples]
    return yaw_limits(samples[-1][0] - samples[0][0], integrate(z),
                      integrate([math.hypot(x, y) for _, x, y, _ in samples]),
                      integrate([max(0, -w) for w in z]), min(z))


def yaw_ramp(samples):
    """After acquired stillness: (time, corrected_z, static_ok, common_ok).

    Guard booleans stand for independently checked static/common protections,
    including unchanged service deadlines. Return t0 on >5 deg/s, else None.
    Rejection is terminal for this attempt; this is not the full capture FSM.
    """
    if not samples or not samples[0][2] or not samples[0][3]:
        return None
    t0 = None
    for previous, current in zip(samples, samples[1:]):
        t, z, static_ok, common_ok = current
        if (not common_ok or not math.isfinite(t) or not math.isfinite(z)
                or not .003 <= t - previous[0] < .015):
            return None
        if t0 is None:
            if z < RAD:
                if not static_ok:
                    return None
                continue
            t0 = previous[0]
        if t - t0 > Fraction(1, 2) or z < RAD:
            return None
        if z > 5 * RAD:
            return t0
    return None


class BaselineTests(unittest.TestCase):
    def test_static_vector_boundaries(self):
        self.assertTrue(static([(-.25, 0, G), (.25, 0, G)], [(-RAD, 0, 0), (RAD, 0, 0)]))
        self.assertFalse(static([(-.2, -.2, G), (.2, .2, G)], [ZERO, ZERO]))
        self.assertFalse(static([Z, Z], [(-1.01 * RAD, 0, 0), (1.01 * RAD, 0, 0)]))

    def test_face_boundaries_and_bijection(self):
        self.assertTrue(in_cone((math.sin(9 * RAD), 0, math.cos(9 * RAD)), 2, 1))
        self.assertFalse(in_cone((math.sin(11 * RAD), 0, math.cos(11 * RAD)), 2, 1))
        faces = [(tuple(sign * G if i == axis else 0 for i in range(3)), axis, sign)
                 for axis in range(3) for sign in (-1, 1)]
        self.assertEqual(candidates(faces), [((0, 1, 2), (1, 1, 1))])
        self.assertFalse(candidates([(faces[0][0], 0, 1), *faces[1:]]))
        self.assertFalse(candidates([((-v[0], v[1], v[2]), axis, sign) for v, axis, sign in faces]))

    def test_gyro_disjoint_and_strict_residual(self):
        first, second = range(625), range(625, 1250)
        estimate = [ZERO] * 625
        self.assertTrue(gyro_check(first, second, estimate, [(0, 0, .99 * RAD)] * 625))
        self.assertFalse(gyro_check(first, second, estimate, [(0, 0, RAD)] * 625))
        self.assertFalse(gyro_check(first, range(624, 1249), estimate, estimate))
        broken = list(second)
        del broken[100]
        self.assertFalse(window(broken))

    def test_yaw_thresholds(self):
        self.assertTrue(yaw_limits(.5, 30 * RAD, 7.5 * RAD, 0, 0))
        self.assertTrue(yaw_limits(4, 90 * RAD, 10 * RAD, 0, 0))
        self.assertFalse(yaw_limits(4.01, 90 * RAD, 0, 0, 0))
        self.assertFalse(yaw_limits(1, 30 * RAD, 8 * RAD, 0, 0))
        self.assertFalse(yaw_limits(1, 60 * RAD, 10.01 * RAD, 0, 0))
        self.assertFalse(yaw_limits(1, 60 * RAD, 0, RAD, 0))
        self.assertFalse(yaw_limits(1, 60 * RAD, 0, 0, -RAD))

    def test_positive_progressive_ramp_and_t0(self):
        samples = [(Fraction(i, 208), 0, True, True) for i in range(10)]
        samples += [(Fraction(i, 208), (1 + (i - 10) / 20) * RAD, False, True)
                    for i in range(10, 92)]
        self.assertEqual(yaw_ramp(samples), Fraction(9, 208))
        self.assertIsNone(yaw_ramp(samples[:-1]))  # equality 5 is not a trigger

    def test_ramp_interruption_inversion_and_wrong_axis(self):
        for z, static_ok in [(-RAD, False), (.5 * RAD, False)]:
            with self.subTest(z=z):
                self.assertIsNone(yaw_ramp([(0, 0, True, True),
                                           (Fraction(1, 208), z, static_ok, True),
                                           (Fraction(2, 208), 6 * RAD, False, True)]))
        for z in (.99 * RAD, -RAD):
            self.assertIsNone(yaw_ramp([(0, 0, True, True),
                                       (Fraction(1, 208), RAD, False, True),
                                       (Fraction(2, 208), z, True, True),
                                       (Fraction(3, 208), 6 * RAD, False, True)]))

    def test_ramp_deadline_inclusive_and_common_guards(self):
        samples = [(Fraction(i, 208), RAD if i else 0, not i, True)
                   for i in range(105)]
        samples[-1] = (Fraction(104, 208), 6 * RAD, False, True)
        self.assertEqual(yaw_ramp(samples), 0)  # exactly 0.5 s from previous sample
        self.assertIsNone(yaw_ramp(samples[:-1] + [(Fraction(104, 208), 5 * RAD, False, True)]))
        late = samples[:-1] + [(Fraction(104, 208), 5 * RAD, False, True),
                              (Fraction(105, 208), 6 * RAD, False, True)]
        self.assertIsNone(yaw_ramp(late))
        self.assertIsNone(yaw_ramp(samples[:-1] + [(Fraction(104, 208), 6 * RAD, False, False)]))
        self.assertIsNone(yaw_ramp(samples[:10] + samples[14:]))

    def test_yaw_integration_and_transverse_no_cancellation(self):
        samples = [(float(Fraction(i, 208)), 0, 0, 60 * RAD) for i in range(209)]
        self.assertTrue(yaw(samples))
        self.assertFalse(yaw([(t, (-1) ** i * 12 * RAD, 0, z) for i, (t, _, _, z) in enumerate(samples)]))
        self.assertFalse(yaw([(t, x, y, -z) for t, x, y, z in samples]))
        self.assertFalse(yaw(samples[:50] + samples[54:]))
        self.assertFalse(yaw(samples[:50] + [samples[49]] + samples[50:]))
        self.assertFalse(yaw(samples[:-1] + [(1, 0, 0, math.nan)]))


if __name__ == '__main__':
    unittest.main(verbosity=2)
