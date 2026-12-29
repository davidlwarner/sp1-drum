import { flavorDrum } from './flavor-drum.js';
import { flavorDub } from './flavor-dub.js';
import { flavorHiphop } from './flavor-hiphop.js';

/**
 * Flavor Registry — adding a new takt firmware flavor only requires creating
 * a new data module (e.g. flavor-fm.js) and adding it to this array.
 */
export const FLAVORS = [flavorDrum, flavorDub, flavorHiphop];

export function getFlavorById(id) {
  return FLAVORS.find((flavor) => flavor.id === id) || FLAVORS[0];
}
