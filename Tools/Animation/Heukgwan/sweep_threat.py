"""Short-horizon geometric estimate for the headless counter-sweep test.

This is a test driver, not the game's damage query. The ability clock/arc lock
are reconstructed from montage samples; sphere vs capsule is conservative and
does not reproduce skeletal-body overlap or crystal-cover filtering.
"""
import math


def angle_delta(a, b):
    return (a - b + 180) % 360 - 180


def predict(sample, previous, config, arc_center, horizon=.12):
    if previous is None or arc_center is None:
        return None
    dt = sample['t'] - previous['t']
    if dt <= 0 or dt > .1:
        return None
    yaw_rate = angle_delta(sample['yaw'], previous['yaw']) / dt
    # Do not extrapolate the abrupt pre-sweep animation turn as an incoming hit.
    if abs(yaw_rate) > 360:
        return None
    mouth_velocity = [(a-b)/dt for a,b in zip(sample['mouth'], previous['mouth'])]
    for step in range(7):
        future = horizon * step / 6
        elapsed = sample['elapsed'] + future * sample['dilation']
        if not config['windup'] <= elapsed <= config['windup'] + config['active']:
            continue
        mouth = [a+v*future for a,v in zip(sample['mouth'], mouth_velocity)]
        player = [a+v*future for a,v in zip(sample['player'], sample['velocity'])]
        yaw = sample['yaw'] + yaw_rate*future
        bearing = math.degrees(math.atan2(player[1]-mouth[1], player[0]-mouth[0]))
        alpha = (elapsed-config['windup'])/config['active']
        arc = arc_center + config['arc_from'] + (config['arc_to']-config['arc_from'])*alpha
        mouth_error = abs(angle_delta(bearing, yaw))
        arc_error = abs(angle_delta(bearing, arc))
        if max(mouth_error, arc_error) > config['half_angle']:
            continue
        radians = math.radians(yaw)
        x,y,z = config['offset']
        area = [mouth[0]+x*math.cos(radians)-y*math.sin(radians),
                mouth[1]+x*math.sin(radians)+y*math.cos(radians), mouth[2]+z]
        # A capsule bound only rejects impossible overlap; runtime damage logs
        # remain authoritative for the actual player collision bodies.
        vertical = max(0, abs(area[2]-player[2])-sample['capsule_half_height']+sample['capsule_radius'])
        distance = math.sqrt((area[0]-player[0])**2+(area[1]-player[1])**2+vertical**2)
        if distance <= config['radius']+sample['capsule_radius']:
            return {'eta':future, 'mouth_error':mouth_error, 'arc_error':arc_error,
                    'sphere_capsule_distance':distance, 'elapsed_estimate':elapsed}
    return None
