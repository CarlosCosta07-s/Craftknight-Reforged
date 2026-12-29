from __future__ import annotations

import importlib.util
import unittest

AVAILABLE = all(importlib.util.find_spec(name) for name in ("numpy", "PIL", "scipy"))


@unittest.skipUnless(AVAILABLE, "model tools need NumPy, Pillow and SciPy")
class FieldModelTests(unittest.TestCase):
    def test_outline_of_a_rectangle_simplifies_to_its_corners(self):
        import numpy as np
        from tools.field_models import outline, simplify

        mask = np.zeros((6, 8), bool)
        mask[1:5, 2:7] = True
        (loop,) = outline(mask)
        self.assertEqual(set(simplify(loop, 1.0)), {(2, 1), (7, 1), (7, 5), (2, 5)})

    def test_beam_has_no_faces_toward_the_ground(self):
        from PIL import Image
        from tools.field_models import beam_model

        class Flat:
            def upright(self, sx, sy, d):
                return (sx, d, -sy)

        faces = []
        beam_model(Image.new("RGBA", (10, 20), (200, 120, 40, 255)), 4.0, (6, 16), Flat(),
                   lambda role, tint, corners: faces.append((role, corners)))
        sides = [corners for role, corners in faces if role == "side"]
        self.assertTrue(sides)
        for corners in sides:
            self.assertFalse(all(point[2] == -20 for point, _, _ in corners))


if __name__ == "__main__":
    unittest.main()
