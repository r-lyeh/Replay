// move3d.c - n nodes' places moved by their velocities: p[i] += v[i] * dt, x y z each (docs/C2.md "Kernels on
// typed components": w:gather the nodes' fields into buffers, this, w:scatter them back; runtime/tests/run.lua)
void move3d(double *p, const double *v, int n, double dt) {
  for (int i = 0; i < n * 3; i++) p[i] += v[i] * dt;
}
