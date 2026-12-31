"""Lossless dielectric films. Order is air to substrate, all lengths in nm."""
import numpy as np

WAVES = np.arange(400., 701., 2.)
PRESETS = ("Broadband pair", "Single layer AR", "Green mirror", "Blue mirror", "Bare glass")
CUSTOM = "Custom film stack"


def preset(name, wavelength=550., substrate=1.52):
    # At normal incidence the two-layer matching condition is n2/n1=sqrt(ns).
    indices = {
        PRESETS[0]: [1.38, 1.38*float(substrate)**.5],
        PRESETS[1]: [float(substrate)**.5],
        PRESETS[2]: [2.30, 1.46]*5,
        PRESETS[3]: [2.30, 1.46]*5,
        PRESETS[4]: []
    }[name]
    if name == PRESETS[3]:
        wavelength = 460.
    return [[n, wavelength/(4*n)] for n in indices]


def validate(layers):
    if not isinstance(layers, (list, tuple)) or len(layers) > 32:
        raise ValueError("Use 0 to 32 films")
    for pair in layers:
        if (not isinstance(pair, (list, tuple)) or len(pair) != 2
                or not all(type(v) in (float, int) for v in pair)
                or not 1 <= pair[0] <= 5 or not .01 <= pair[1] <= 20000):
            raise ValueError("Each film needs an index of 1 to 5 and thickness of 0.01 to 20000 nm")
    return [[float(n), float(d)] for n, d in layers]


def reflectance(layers, substrate, wavelength=WAVES, angle=0., scales=None):
    """Sum coherent reflections from the back face up, separately for s and p."""
    layers = validate(layers)
    w = np.asarray(wavelength, float)
    ns = np.asarray(substrate, float)
    if not (0 <= angle <= 85 and np.all((ns >= 1) & (ns <= 6)) and np.all(w > 0)):
        raise ValueError("Check substrate, wavelength and angle (0 to 85 degrees)")
    if scales is None:
        scales = np.ones((len(layers), 1))
    sin2 = np.sin(np.deg2rad(angle))**2

    def admittance(n):
        q = np.sqrt(n*n-sin2)
        return (q, n*n/q)

    lower = admittance(ns)
    r = [0., 0.]
    for i in reversed(range(len(layers))):
        n, d = layers[i]
        upper = admittance(n)
        phase = np.exp(4j*np.pi*d*scales[i]*upper[0]/w)
        for k in range(2):
            a = (upper[k]-lower[k])/(upper[k]+lower[k])
            r[k] = phase*(a+r[k])/(1+a*r[k])
        lower = upper
    air = admittance(1.)
    power = []
    for k in range(2):
        a = (air[k]-lower[k])/(air[k]+lower[k])
        power.append(np.clip(np.abs((a+r[k])/(1+a*r[k]))**2, 0, 1)+np.zeros_like(w))
    return np.array(power)


def analyze(layers, substrate, angle, tolerance, target=550., samples=128):
    """Independent uniform thickness error, and a separate systematic bias sweep."""
    layers = validate(layers)
    if not (0 <= tolerance <= 30 and 400 <= target <= 700 and 2 <= samples <= 512):
        raise ValueError("Use 0–30% thickness error and 400–700 nm target")
    s, p = reflectance(layers, substrate, angle=angle)
    nominal = (s+p)/2
    def ensemble(scales):
        if not layers:
            return np.broadcast_to(nominal, (scales.shape[1], len(WAVES)))
        return reflectance(layers, substrate, WAVES, angle, scales).mean(axis=0)
    rng = np.random.default_rng(602)
    batch = ensemble(1+rng.uniform(-1, 1, (len(layers), samples, 1))*tolerance/100)
    bias = np.linspace(-tolerance, tolerance, 81)
    sweep = ensemble(np.broadcast_to(1+bias[None, :, None]/100, (len(layers), len(bias), 1)))
    lo, hi = np.percentile(batch, (5, 95), axis=0)
    at = np.array([np.interp(target, WAVES, row) for row in batch])
    return dict(s=s, p=p, nominal=nominal, low=lo, high=hi, bias=bias, sweep=sweep,
                target_band=np.percentile(at, (5, 95)), target=np.interp(target, WAVES, nominal))
